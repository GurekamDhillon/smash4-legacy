-- Each browser has one ballot per design. Featured stars use the host's ballot.
CREATE TABLE IF NOT EXISTS ballot (
  voter TEXT NOT NULL, design TEXT NOT NULL,
  vote INTEGER NOT NULL DEFAULT 0 CHECK (vote IN (-1,0,1)),
  star INTEGER NOT NULL DEFAULT 0 CHECK (star IN (0,1)),
  PRIMARY KEY(voter,design)
) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS by_logo ON ballot(design);
CREATE TABLE IF NOT EXISTS logo_settings (name TEXT PRIMARY KEY);
-- Do not re-add a highlight after the host removes it.
INSERT OR IGNORE INTO ballot(voter,design,star)
 SELECT 'hero', 'U12', 1 WHERE NOT EXISTS (SELECT 1 FROM logo_settings WHERE name='seeded')
 UNION ALL SELECT 'hero','U13',1 WHERE NOT EXISTS (SELECT 1 FROM logo_settings WHERE name='seeded');
INSERT OR IGNORE INTO logo_settings(name) VALUES ('seeded');
