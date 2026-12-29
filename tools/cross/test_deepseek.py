"""Offline launcher tests. No real credentials, network requests or VMs."""
from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import secrets
import sys
import unittest
from unittest.mock import AsyncMock, Mock, patch

if __package__:
    from . import deepseek, vm
else:
    import deepseek
    import vm


READY = b"AIOS-READY deepseek-flash\n"


def fake_key():
    return b"sk-" + secrets.token_hex(24).encode()


class AccountTests(unittest.TestCase):
    def setUp(self):
        self.key = fake_key()
        guard = patch("socket.create_connection", side_effect=AssertionError("Unexpected network"))
        guard.start()
        self.addCleanup(guard.stop)
        client = patch("http.client.HTTPSConnection")
        self.client = client.start()
        self.addCleanup(client.stop)
        self.connection = self.client.return_value
        self.connection.__enter__.return_value = self.connection
        self.response = self.connection.getresponse.return_value
        self.response.__enter__.return_value = self.response

    def check(self, status, data):
        self.response.status = status
        self.response.read.side_effect = io.BytesIO(data).read
        deepseek.validate_account(self.key)

    def test_only_queries_official_model_list(self):
        self.check(200, b'{"data":[{"id":"another-model"},{"id":"deepseek-flash"}]}')
        self.client.assert_called_once()
        self.assertEqual(self.client.call_args.args[0], "api.deepseek.com")
        self.assertGreater(self.client.call_args.kwargs["timeout"], 0)
        self.connection.request.assert_called_once()
        args, kwargs = self.connection.request.call_args
        self.assertEqual(args[:2], ("GET", "/models"))
        headers = kwargs["headers"] if "headers" in kwargs else args[3]
        token = {k.lower(): v for k, v in headers.items()}["authorization"]
        self.assertIn(token, (b"Bearer " + self.key, "Bearer " + self.key.decode()))

    def test_only_retry_the_tls_handshake_before_authentication(self):
        self.connection.connect.side_effect = [ConnectionResetError(), None]
        self.check(200, b'{"data":[{"id":"deepseek-flash"}]}')
        self.assertEqual(self.client.call_count, 2)
        self.assertEqual(self.client.call_args.kwargs["source_address"], ("0.0.0.0", 0))
        self.connection.request.assert_called_once()
        self.client.reset_mock()
        self.connection.connect.side_effect = None
        self.connection.request.side_effect = ConnectionResetError()
        with self.assertRaises(RuntimeError):
            deepseek.validate_account(self.key)
        self.client.assert_called_once()
        self.connection.request.assert_called_once()

    def test_refuses_errors_and_missing_model_without_echoing_server_data(self):
        private = b"response-" + self.key
        for status, body in ((401, private), (302, private), (200, b"bad JSON " + private),
                             (200, b'{"data":[{"id":"deepseek-flash-other"}]}'),
                             (200, b'{"data":[{"id":"deepseek-flash"}]}' + b" " * 262144),
                             (200, b'{"data":[]}')):
            with self.subTest(status=status), io.StringIO() as output, \
                    redirect_stdout(output), redirect_stderr(output):
                self.connection.request.reset_mock()
                with self.assertRaises(RuntimeError) as error:
                    self.check(status, body)
                self.connection.request.assert_called_once()
                self.assertNotIn(self.key.decode(), output.getvalue() + str(error.exception))


class EnrollmentTests(unittest.TestCase):
    def setUp(self):
        self.project = Path("unused-test-project")
        self.path = Mock()
        self.path.is_file.return_value = False
        self.key = fake_key()
        self.store = Mock()
        self.store.prompt.return_value = self.key
        self.validate = Mock()
        self.launch = AsyncMock(return_value=0)
        hooks = patch.multiple(deepseek, profile=Mock(return_value=self.path),
                               win_key=self.store, validate_account=self.validate, launch=self.launch)
        hooks.start()
        self.addCleanup(hooks.stop)
        self.output = io.StringIO()
        streams = patch.multiple(sys, stdout=self.output, stderr=self.output)
        streams.start()
        self.addCleanup(streams.stop)

    def tearDown(self):
        self.assertNotIn(self.key.decode(), self.output.getvalue())

    def test_enroll_once_before_launch(self):
        self.store.save.side_effect = lambda *_: self.validate.assert_called_once_with(self.key)
        self.assertEqual(deepseek.start(self.project, ["qemu"]), 0)
        self.store.save.assert_called_once_with(self.path, self.key)
        self.path.is_file.return_value = True
        self.assertEqual(deepseek.start(self.project, ["qemu"]), 0)
        self.store.prompt.assert_called_once()
        self.validate.assert_called_once_with(self.key)
        self.store.save.assert_called_once()
        self.assertEqual(self.launch.await_count, 2)
        self.launch.assert_awaited_with(self.path, ["qemu"])

    def test_cancel_or_failed_validation_does_not_save_or_launch(self):
        self.validate.side_effect = RuntimeError("Rejected")
        self.assertNotEqual(deepseek.start(self.project, ["qemu"]), 0)
        self.path.is_file.return_value = True
        self.assertNotEqual(deepseek.settings(self.project, ["set"]), 0)
        self.assertEqual(self.validate.call_count, 2)
        self.store.prompt.side_effect = KeyboardInterrupt
        self.assertNotEqual(deepseek.settings(self.project, ["set"]), 0)
        self.assertEqual(self.validate.call_count, 2)
        self.store.save.assert_not_called()
        self.store.forget.assert_not_called()
        self.launch.assert_not_called()

    def test_forget_only_erases_local_profile(self):
        self.assertEqual(deepseek.settings(self.project, ["forget"]), 0)
        self.store.forget.assert_called_once_with(self.path)
        self.store.prompt.assert_not_called()
        self.store.load.assert_not_called()
        self.validate.assert_not_called()
        self.launch.assert_not_called()


class ActivationTests(unittest.IsolatedAsyncioTestCase):
    async def exchange(self, first, reply=None, success=False):
        path = Path("unused-test-path")
        key = fake_key()
        writer = Mock(drain=AsyncMock())
        with patch.object(deepseek.win_key, "load", return_value=key) as load, \
                io.StringIO() as output, redirect_stdout(output), redirect_stderr(output):
            async def read():
                self.assertLessEqual(reader.readline.await_count, 2)
                if reader.readline.await_count == 1:
                    load.assert_not_called()
                    writer.write.assert_not_called()
                    return first
                load.assert_called_once_with(path)
                writer.write.assert_called_once_with(b"AIOS-KEY " + key + b"\n")
                writer.drain.assert_awaited_once()
                return reply if reply is not None else key + b"\n"

            reader = Mock(readline=AsyncMock(side_effect=read))
            if success:
                await deepseek.activate(reader, writer, path)
            else:
                with self.assertRaises(RuntimeError) as error:
                    await deepseek.activate(reader, writer, path)
                self.assertNotIn(key.decode(), str(error.exception))
            self.assertNotIn(key.decode(), output.getvalue())
            self.assertEqual(reader.readline.await_count, 2 if first == READY else 1)
            self.assertEqual(load.call_count, int(first == READY))
            self.assertEqual(writer.write.call_count, int(first == READY))

    async def test_one_shot_handshake(self):
        await self.exchange(READY, b"AIOS-OK\n", success=True)

    async def test_no_load_before_exact_offer(self):
        for first in (b"", b"AIOS-READY\n", b"AIOS-READY deepseek-v4-pro\n", b"AIOS-OK\n"):
            with self.subTest(first=first):
                await self.exchange(first)

    async def test_never_retry_after_sending(self):
        for reply in (b"", READY, b"AIOS-DENIED\n", None):
            with self.subTest(reply=reply):
                await self.exchange(READY, reply)

    async def test_sdl_initialization_error_only_reports_a_fixed_hint(self):
        stream = Mock(read=AsyncMock(side_effect=[
            b"QEMU: SDL failed to initialize audio su", b"bsystem " + fake_key(), b""]))
        self.assertEqual(await deepseek._qemu_diagnostic(stream),
                         "QEMU 无法初始化 SDL 音频。请检查 Windows 音频服务、默认设备和 SDL 音频驱动设置。")

    async def test_qemu_exits_before_offer_without_reading_key_or_printing_stderr(self):
        private = fake_key()
        guest = Mock(returncode=None, wait=AsyncMock(return_value=1))
        guest.stdout.readline = AsyncMock(return_value=b"")
        guest.stderr.read = AsyncMock(side_effect=[
            b"QEMU: Could not initialize Direct", b"SoundCapture: " + private, b""])
        with patch.object(deepseek.asyncio, "create_subprocess_exec", return_value=guest) as spawn, \
                patch.object(deepseek.win_key, "load") as load, \
                redirect_stderr(io.StringIO()) as output:
            self.assertEqual(await deepseek.launch(Path("unused"), ["qemu"]), 1)
        load.assert_not_called()
        guest.stdin.write.assert_not_called()
        guest.terminate.assert_not_called()
        guest.wait.assert_awaited_once()
        spawn.assert_awaited_once()
        text = output.getvalue()
        self.assertIn("未发送密钥", text)
        self.assertIn("录音设备", text)
        self.assertIn("退出码 1", text)
        self.assertNotIn(private.decode(), text)
        self.assertNotIn("旧窗口", text)


class LauncherTests(unittest.TestCase):
    def test_daily_boot_requires_enrollment_and_explicit_run_stays_offline(self):
        import dev
        with patch.object(dev.vm, "run", return_value=0) as run, \
                patch("deepseek.enrolled", side_effect=[False, True]) as enrolled:
            for args, expected in (([], []), ([], ["--deepseek"]),
                                   (["run"], []), (["run", "aarch64"], ["aarch64"])):
                with self.subTest(args=args, expected=expected), \
                        patch.object(sys, "argv", ["AIOS.cmd", *args]):
                    self.assertEqual(dev.main(), 0)
                    run.assert_called_with(expected)
            self.assertEqual(enrolled.call_count, 2)


class DeviceTests(unittest.TestCase):
    @patch.object(vm, "folder", return_value=Path("."))
    def test_separate_channel_only_for_automatic_launch(self, _folder):
        for arch in vm.ARCHES:
            for automatic in (True, False):
                with self.subTest(arch=arch, automatic=automatic):
                    args = vm.command(arch, Path("test.img"), deepseek=automatic, network=not automatic)
                    kernel = args[args.index("-append") + 1].split()
                    self.assertIn("aios.net=1", kernel)
                    self.assertIn("-netdev", args)
                    self.assertIn("aios.canvas02=1", kernel)
                    self.assertEqual("aios.deepseek=1" in kernel, automatic)
                    self.assertEqual([v for k, v in zip(args, args[1:]) if k == "-serial"], ["vc"])
                    ports = [v for k, v in zip(args, args[1:])
                             if k == "-device" and v.startswith("virtserialport,")]
                    self.assertEqual(len(ports), int(automatic))
                    self.assertEqual(args.count("-chardev"), int(automatic))
                    if automatic:
                        channel = args[args.index("-chardev") + 1].split(",")
                        self.assertEqual(channel[0], "stdio")
                        self.assertIn("mux=off", channel)
                        name = next(item[3:] for item in channel if item.startswith("id="))
                        self.assertIn("chardev=" + name, ports[0].split(","))
                        self.assertIn("name=org.aios.deepseek", ports[0].split(","))

    @patch.object(vm, "folder", return_value=Path("."))
    def test_disallow_incompatible_modes(self, _folder):
        for options in ({"terminal": True}, {"debug": True}, {"test_port": 12345},
                        {"mode": "protocol"}, {"mode": "1"}, {"mode": "serial"}):
            with self.subTest(options=options), self.assertRaises(ValueError):
                vm.command("x86_64", Path("test.img"), deepseek=True, **options)


if __name__ == "__main__":
    unittest.main()
