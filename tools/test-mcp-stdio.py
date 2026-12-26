"""Drive the test-only MCP stdio endpoint with an independent Python peer."""

import json
from pathlib import Path
import subprocess
import sys


def request(method, token=None, **params):
    msg = {"jsonrpc": "2.0", "method": method, "params": params}
    if token is not None:
        msg["id"] = token
    return json.dumps(msg, ensure_ascii=False).encode("utf-8")


def exercise(binary):
    text = "画布\nOrbit"
    inputs = [
        request("tools/list", 1),
        request("initialize", 2, protocolVersion="unsupported",
                clientInfo={"name": "fixture", "version": "1"}, capabilities={}),
        request("tools/list", 3),
        request("notifications/initialized"),
        request("ping", 4),
        request("tools/list", "list"),
        request("tools/call", 5, name="echo", arguments={"message": text}),
        request("tools/call", 5, name="echo", arguments={"message": "replayed"}),
        request("tools/call", "5", name="echo"),
        request("tools/call", 6, name="unknown"),
        request("tools/call", 7, name="echo", arguments=[]),
        request("tools/list", 8, cursor="bad"),
        request("unknown", 9),
        request("notifications/not_implemented"),
        request("tools/call", name="echo", arguments={"message": "notification"}),
        b'{"jsonrpc":"2.0","method":"tools/call","id":10,"params":'
        b'{"name":"echo","arguments":{"message":"first","message":"second"}}}',
        b'{"jsonrpc":"2.0","id":null,"method":"ping"}',
        b'{"jsonrpc":"2.0","id":11,"method":"ping","params":{"bad":"\xff"}}',
        b'null',
        b"[" * 80 + b"]" * 80,
        b"x" * (256 * 1024 + 9),
        request("ping", 12),
    ]
    run = subprocess.run([Path(binary).resolve(), "--stdio"], input=b"\n".join(inputs)+b"\n",
                         stdout=subprocess.PIPE, check=True, timeout=15)
    replies = [json.loads(line) for line in run.stdout.splitlines()]
    assert len(replies) == len(inputs) - 3
    assert all(item["jsonrpc"] == "2.0" for item in replies)
    assert replies[0]["error"]["code"] == -32002
    assert replies[1]["result"]["protocolVersion"] == "2025-11-25"
    assert replies[1]["result"]["capabilities"] == {"tools": {}}
    assert replies[2]["error"]["code"] == -32002
    assert replies[3]["result"] == {}
    assert replies[4]["id"] == "list"
    tools = replies[4]["result"]["tools"]
    assert len(tools) == 1 and tools[0]["name"] == "echo"
    assert tools[0]["inputSchema"]["required"] == ["message"]
    reply = replies[5]["result"]
    assert not reply["isError"] and reply["structuredContent"] == {"tool": "echo", "message": text}
    assert json.loads(reply["content"][0]["text"]) == reply["structuredContent"]
    assert replies[6]["id"] == 5 and replies[6]["error"]["code"] == -32600
    assert replies[7]["id"] == "5" and replies[7]["result"]["isError"]
    assert [x["error"]["code"] for x in replies[8:-1]] == [
        -32602, -32602, -32602, -32601, -32700, -32600, -32700, -32600, -32700, -32700]
    assert replies[-1] == {"jsonrpc": "2.0", "id": 12, "result": {}}
    print("PASS MCP stdio handshake, framing, tool discovery, execution, error handling and recovery")


if __name__ == "__main__":
    exercise(sys.argv[1])
