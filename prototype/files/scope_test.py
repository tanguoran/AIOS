"""Executable design examples for project search. No production storage or network.

The test database represents one paired volume. The caller supplies the trusted
account and service. All IDs and evidence below stay inside the test process.
"""
from pathlib import Path
import sqlite3
import tempfile
import unittest


SCHEMA = """
CREATE TABLE nodes (
    owner, id, parent, name, content_rev, trashed DEFAULT 0, edge_rev DEFAULT 1,
    PRIMARY KEY(owner, id), UNIQUE(owner, parent, name)
);
CREATE TRIGGER change_edge AFTER UPDATE OF parent, trashed ON nodes
WHEN OLD.parent IS NOT NEW.parent OR OLD.trashed != NEW.trashed
BEGIN
    UPDATE nodes SET edge_rev = edge_rev + 1 WHERE owner = NEW.owner AND id = NEW.id;
END;
CREATE TABLE grants (
    owner, project, service, epoch, enabled, body,
    PRIMARY KEY(owner, project, service)
);
CREATE TABLE exclusions (
    owner, project, service, id, PRIMARY KEY(owner, project, service, id)
);
INSERT INTO grants VALUES ('A', 'cam', 'model', 1, 1, 1);
INSERT INTO nodes(owner, id, parent, name, content_rev) VALUES
    ('A', 'home', NULL, '我的文件', NULL),
    ('A', 'projects', 'home', '项目', NULL),
    ('A', 'cam', 'projects', '相机固件', NULL),
    ('A', 'review', 'cam', '评审', NULL),
    ('A', 'notes', 'review', '标定记录.md', 7),
    ('A', 'private', 'home', '文档', NULL),
    ('A', 'other', 'private', '标定记录.md', 7),
    ('B', 'notes', 'review', '标定记录.md', 7);
"""

# Walk through the grant root to the actual user root. A trashed parent above
# the project must also revoke visibility. UNION bounds a malformed cycle.
ANCESTRY = """
WITH RECURSIVE ancestry(id, parent, edge_rev, trashed, content_rev) AS (
    SELECT id, parent, edge_rev, trashed, content_rev FROM nodes
        WHERE owner = :owner AND id = :candidate
    UNION
    SELECT n.id, n.parent, n.edge_rev, n.trashed, n.content_rev
        FROM nodes AS n JOIN ancestry AS child ON n.id = child.parent
        WHERE n.owner = :owner
)
SELECT a.id, a.parent, a.edge_rev, a.content_rev FROM ancestry a
WHERE NOT EXISTS (SELECT 1 FROM ancestry WHERE trashed)
  AND NOT EXISTS (SELECT 1 FROM exclusions WHERE owner = :owner AND project = :project
                   AND service = :service AND id IN (SELECT id FROM ancestry))
ORDER BY a.id
"""


def evidence(db, candidate="notes", revision=7, *, owner="A", service="model",
             project="cam", sharing=True):
    """Construct a local comparison key for one text hit in one read snapshot."""
    if not sharing or project == "home":
        return None
    args = dict(owner=owner, service=service, project=project, candidate=candidate)
    grant = db.execute("""SELECT epoch FROM grants WHERE owner = :owner AND project = :project
                          AND service = :service AND enabled AND body""", args).fetchone()
    if not grant:
        return None
    rows = db.execute(ANCESTRY, args).fetchall()
    by_id = {node: (parent, rev) for node, parent, _, rev in rows}
    if by_id.get("home") != (None, None) or project not in by_id or by_id[project][1] is not None:
        return None
    if candidate not in by_id or revision is None or by_id[candidate][1] != revision:
        return None
    edges = tuple((node, parent, edge_rev) for node, parent, edge_rev, _ in rows)
    return owner, service, project, grant[0], candidate, revision, edges


class ProjectScope(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "fixture.sqlite3"
        self.db = sqlite3.connect(self.path)
        self.addCleanup(self.db.close)
        self.db.executescript(SCHEMA)
        self.hit = self.snapshot()
        self.assertIsNotNone(self.hit)

    def snapshot(self, **params):
        with self.db:
            if not self.db.in_transaction:
                self.db.execute("BEGIN")
            return evidence(self.db, **params)

    def test_identity_and_reopen(self):
        with sqlite3.connect(self.path) as reopened:
            self.addCleanup(reopened.close)
            self.assertIsNotNone(evidence(reopened))
        for change in (dict(owner="B"), dict(service="app"), dict(sharing=False),
                       dict(candidate="other"), dict(project="home")):
            self.assertIsNone(self.snapshot(**change))
        self.db.execute("UPDATE grants SET body = 0, epoch = epoch + 1")
        self.assertIsNone(self.snapshot())

    def test_rename_and_same_path_replacement(self):
        self.db.execute("UPDATE nodes SET name = '新名称' WHERE id = 'cam'")
        self.assertEqual(self.snapshot(), self.hit)
        self.db.execute("""INSERT INTO nodes(owner,id,parent,name)
                           VALUES ('A','replacement','projects','相机固件')""")
        self.db.execute("UPDATE nodes SET parent = 'replacement' WHERE id = 'review'")
        self.assertIsNone(self.snapshot())

    def test_file_and_subtree_departure(self):
        for moved, original in (("notes", "review"), ("review", "cam")):
            before = self.snapshot()
            self.db.execute("UPDATE nodes SET parent = 'home' WHERE owner = 'A' AND id = ?", (moved,))
            self.assertIsNone(self.snapshot())
            self.db.execute("UPDATE nodes SET parent = ? WHERE owner = 'A' AND id = ?", (original, moved))
            self.assertIsNotNone(self.snapshot())
            self.assertNotEqual(self.snapshot(), before)

    def test_duplicate_destination_rolls_back_entire_group(self):
        with self.assertRaises(sqlite3.IntegrityError), self.db:
            self.db.execute("""INSERT INTO nodes(owner,id,parent,name)
                               VALUES ('A','archive','review','归档')""")
            self.db.execute("UPDATE nodes SET parent = 'private' WHERE owner = 'A' AND id = 'notes'")
        self.assertIsNone(self.db.execute("SELECT 1 FROM nodes WHERE id = 'archive'").fetchone())
        self.assertEqual(self.snapshot(), self.hit)

    def test_revocation_and_regrant(self):
        self.db.execute("UPDATE grants SET enabled = 0, epoch = epoch + 1")
        self.assertIsNone(self.snapshot())
        self.db.execute("UPDATE grants SET enabled = 1, epoch = epoch + 1")
        self.assertIsNotNone(self.snapshot())
        self.assertNotEqual(self.snapshot(), self.hit)

    def test_old_index_and_exclusion(self):
        self.db.execute("UPDATE nodes SET content_rev = 8 WHERE id = 'notes'")
        self.assertIsNone(self.snapshot())
        self.assertIsNotNone(self.snapshot(revision=8))
        self.db.execute("INSERT INTO exclusions VALUES ('A','cam','model','review')")
        self.assertIsNone(self.snapshot(revision=8))

    def test_trashed_ancestor_and_cycle(self):
        self.db.execute("UPDATE nodes SET trashed = 1 WHERE id = 'projects'")
        self.assertIsNone(self.snapshot())
        self.db.execute("UPDATE nodes SET trashed = 0, parent = 'review' WHERE id = 'projects'")
        self.assertIsNone(self.snapshot())


if __name__ == "__main__":
    unittest.main()
