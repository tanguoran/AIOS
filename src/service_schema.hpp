#pragma once
namespace aios::personal::sql {
// Additive migration. V1/V2 object identifiers, revisions, private fields,
// timers, saved HTML and the order of the original checklist all survive.
inline constexpr const char services[]=R"SQL(
CREATE TABLE IF NOT EXISTS preferences(
 owner INTEGER PRIMARY KEY, revision INTEGER NOT NULL CHECK(revision>=1),
 dark INTEGER NOT NULL CHECK(dark IN (0,1)), grid INTEGER NOT NULL CHECK(grid IN (0,1)),
 reduced INTEGER NOT NULL CHECK(reduced IN (0,1))
) STRICT;
CREATE TABLE IF NOT EXISTS assistant_preferences(
 owner INTEGER PRIMARY KEY, web_search INTEGER NOT NULL CHECK(web_search IN (0,1)),
 read_aloud INTEGER NOT NULL CHECK(read_aloud IN (0,1))
) STRICT;
CREATE TABLE IF NOT EXISTS schedules(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 kind TEXT NOT NULL CHECK(kind IN ('alarm','reminder','event')),
 label TEXT NOT NULL, start_text TEXT NOT NULL, end_text TEXT NOT NULL,
 zone TEXT NOT NULL, recurrence TEXT NOT NULL, last_day TEXT NOT NULL, fold TEXT NOT NULL,
 lead INTEGER NOT NULL CHECK(lead BETWEEN -1 AND 10080),
 all_day INTEGER NOT NULL CHECK(all_day IN (0,1)), enabled INTEGER NOT NULL CHECK(enabled IN (0,1)),
 done INTEGER NOT NULL CHECK(done IN (0,1)),
 PRIMARY KEY(owner,oid,field), FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE
) STRICT;
CREATE TABLE IF NOT EXISTS contacts(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 name TEXT NOT NULL, phone TEXT NOT NULL, email TEXT NOT NULL,
 organization TEXT NOT NULL, address TEXT NOT NULL, birthday TEXT NOT NULL,
 PRIMARY KEY(owner,oid,field), FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE
) STRICT;
CREATE TABLE IF NOT EXISTS entries(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 kind TEXT NOT NULL CHECK(kind IN ('journal','document','calculator')),
 entry_day TEXT NOT NULL, body TEXT NOT NULL,
 CHECK((kind='journal' AND length(entry_day)=10) OR (kind!='journal' AND entry_day='')),
 PRIMARY KEY(owner,oid,field), FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE
) STRICT;
-- Only the state of a completed '=' needs an extra bit. Its lifetime
-- follows the calculator field even if its last view is closed.
CREATE TABLE IF NOT EXISTS calculator_totals(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 PRIMARY KEY(owner,oid,field),
 FOREIGN KEY(owner,oid,field) REFERENCES entries(owner,oid,field) ON DELETE CASCADE
) STRICT;
CREATE TABLE IF NOT EXISTS watches(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 elapsed_ms INTEGER NOT NULL CHECK(elapsed_ms>=0), since_ms INTEGER,
 PRIMARY KEY(owner,oid,field), FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE
) STRICT;
CREATE TABLE IF NOT EXISTS laps(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL, position INTEGER NOT NULL,
 elapsed_ms INTEGER NOT NULL CHECK(elapsed_ms>=0), PRIMARY KEY(owner,oid,field,position),
 FOREIGN KEY(owner,oid,field) REFERENCES watches(owner,oid,field) ON DELETE CASCADE
) STRICT;
-- Position zero is the empty sheet. A clear starts a new visible range.
-- Undo moves the cursor, including across a clear. A new edit after undo
-- replaces only the redo tail of that same drawing in the same transaction.
CREATE TABLE IF NOT EXISTS drawings(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 cursor INTEGER NOT NULL DEFAULT 0 CHECK(cursor>=0),
 tail INTEGER NOT NULL DEFAULT 0 CHECK(tail>=cursor),
 branch INTEGER NOT NULL DEFAULT 0 CHECK(branch>=0),
 PRIMARY KEY(owner,oid,field), FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE
) STRICT;
CREATE TABLE IF NOT EXISTS drawing_steps(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 position INTEGER NOT NULL CHECK(position>0),
 base INTEGER NOT NULL CHECK(base>=0 AND base<=position),
 used INTEGER NOT NULL CHECK(used>=0), stroke TEXT NOT NULL,
 PRIMARY KEY(owner,oid,field,position),
 FOREIGN KEY(owner,oid,field) REFERENCES drawings(owner,oid,field) ON DELETE CASCADE
) STRICT;
CREATE VIEW IF NOT EXISTS field_index AS
 SELECT owner,oid,field,kind FROM properties
 UNION ALL SELECT owner,oid,field,kind FROM schedules
 UNION ALL SELECT owner,oid,field,'contact' FROM contacts
 UNION ALL SELECT owner,oid,field,kind FROM entries
 UNION ALL SELECT owner,oid,field,'stopwatch' FROM watches
 UNION ALL SELECT owner,oid,field,'drawing' FROM drawings;
CREATE TABLE IF NOT EXISTS pending(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL, kind TEXT NOT NULL,
 fire_ms INTEGER NOT NULL, installed_ms INTEGER NOT NULL,
 PRIMARY KEY(owner,oid,field), FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE
) STRICT;
CREATE INDEX IF NOT EXISTS next_fire ON pending(fire_ms);
CREATE TABLE IF NOT EXISTS completed_reminders(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 civil_day INTEGER NOT NULL, completed_ms INTEGER NOT NULL,
 PRIMARY KEY(owner,oid,field,civil_day),
 FOREIGN KEY(owner,oid,field) REFERENCES schedules(owner,oid,field) ON DELETE CASCADE
) STRICT;
CREATE TABLE IF NOT EXISTS notices(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL, kind TEXT NOT NULL,
 fire_ms INTEGER NOT NULL, visible_ms INTEGER NOT NULL, silent INTEGER NOT NULL CHECK(silent IN (0,1)),
 ping INTEGER NOT NULL CHECK(ping IN (0,1)), dismissed INTEGER NOT NULL CHECK(dismissed IN (0,1)),
 PRIMARY KEY(owner,oid,field,fire_ms), FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE
) STRICT;
CREATE INDEX IF NOT EXISTS notice_page ON notices(owner,dismissed,visible_ms DESC);
CREATE INDEX IF NOT EXISTS notice_ping ON notices(owner,ping,visible_ms);
)SQL";
// V1..V3 saved the OUTER rectangle (including the old 3 VU title)
// while HTML and legacy snapshots refer to the content viewport. Preserve
// the original content height, anchor and maximize/restore flag exactly once.
inline constexpr const char removeTitleInset[]=R"SQL(
UPDATE views SET geometry=json_set(geometry,'$[3]',json_extract(geometry,'$[3]')-3)
 WHERE CASE WHEN json_valid(geometry) THEN json_array_length(geometry)=5
   AND json_type(geometry,'$[3]')='integer' AND json_extract(geometry,'$[3]')>=12 ELSE 0 END;
)SQL";
inline constexpr const char importTimers[]=R"SQL(
INSERT OR IGNORE INTO pending(owner,oid,field,kind,fire_ms,installed_ms)
 SELECT owner,oid,field,kind,deadline_ms,0 FROM properties WHERE kind='timer' AND deadline_ms IS NOT NULL;
)SQL";
} // namespace aios::personal::sql
