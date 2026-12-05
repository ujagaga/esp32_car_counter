import calendar
import json
import os
import re
import sqlite3
import time

import appsettings

db_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), appsettings.DB_NAME)

DEVICE_IDS = ("camera", "laser")


def open_db():
    connection = sqlite3.connect(db_path)
    connection.row_factory = sqlite3.Row
    return connection


def close_db(connection):
    connection.close()


def _column_names(connection, table: str) -> set[str]:
    return {row["name"] for row in connection.execute(f"PRAGMA table_info({table})")}


def setup_initial_db():
    connection = open_db()
    try:
        # Serialize schema creation when several CGI processes start together.
        connection.execute("BEGIN IMMEDIATE")
        exists = connection.execute(
            "SELECT 1 FROM sqlite_master WHERE type='table' AND name='users'").fetchone()
        if not exists:
            connection.execute("""
                CREATE TABLE users (
                    email TEXT NOT NULL UNIQUE,
                    token TEXT UNIQUE,
                    approval_token TEXT,
                    picture TEXT,
                    authorized INTEGER DEFAULT 0,
                    last_seen INTEGER
                )
            """)
            connection.execute("INSERT INTO users (email, authorized) VALUES (?, 2)",
                               (appsettings.ADMIN_EMAIL,))
        # Single row: the latest count uploaded by whichever module reported most recently.
        connection.execute("""
            CREATE TABLE IF NOT EXISTS count (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                free INTEGER NOT NULL,
                updated_at INTEGER NOT NULL,
                device TEXT NOT NULL DEFAULT 'camera'
            )
        """)
        if "device" not in _column_names(connection, "count"):
            connection.execute("ALTER TABLE count ADD COLUMN device TEXT NOT NULL DEFAULT 'camera'")

        # Per-module device state ('camera' and 'laser'): each keeps its own count, settings
        # revision, reported settings, logs, and status.
        connection.execute("""
            CREATE TABLE IF NOT EXISTS devices (
                id TEXT PRIMARY KEY CHECK (id IN ('camera', 'laser')),
                free INTEGER,
                updated_at INTEGER,
                rev INTEGER NOT NULL DEFAULT 0,
                pending TEXT,
                device_rev INTEGER,
                reported TEXT,
                reported_at INTEGER,
                want_log INTEGER NOT NULL DEFAULT 0,
                log TEXT,
                status TEXT,
                log_at INTEGER
            )
        """)
        for device_id in DEVICE_IDS:
            connection.execute("INSERT INTO devices (id) VALUES (?) ON CONFLICT(id) DO NOTHING", (device_id,))

        # One-time migration from legacy single-device table (`device`, id = 1) into `devices` ('camera').
        legacy_exists = connection.execute(
            "SELECT 1 FROM sqlite_master WHERE type='table' AND name='device'").fetchone()
        if legacy_exists:
            cam = connection.execute("SELECT * FROM devices WHERE id = 'camera'").fetchone()
            legacy = connection.execute("SELECT * FROM device WHERE id = 1").fetchone()
            cnt = connection.execute("SELECT free, updated_at FROM count WHERE id = 1").fetchone()
            if (legacy and cam and cam["reported"] is None and cam["log"] is None
                    and cam["rev"] == 0 and cam["device_rev"] is None):
                connection.execute("""
                    UPDATE devices SET
                        free = ?, updated_at = ?, rev = ?, pending = ?, device_rev = ?,
                        reported = ?, reported_at = ?, want_log = ?, log = ?, status = ?, log_at = ?
                    WHERE id = 'camera'
                """, (
                    cnt["free"] if cnt else None,
                    cnt["updated_at"] if cnt else None,
                    legacy["rev"], legacy["pending"], legacy["device_rev"],
                    legacy["reported"], legacy["reported_at"], legacy["want_log"],
                    legacy["log"], legacy["status"], legacy["log_at"],
                ))

        # Device log lines collected for tuning; `at` is Unix time (UTC) estimated from the uptime.
        connection.execute("""
            CREATE TABLE IF NOT EXISTS log_lines (
                at INTEGER NOT NULL,
                line TEXT NOT NULL UNIQUE,
                device TEXT NOT NULL DEFAULT 'camera'
            )
        """)
        if "device" not in _column_names(connection, "log_lines"):
            connection.execute("ALTER TABLE log_lines ADD COLUMN device TEXT NOT NULL DEFAULT 'camera'")
        connection.commit()
    finally:
        close_db(connection)


def get_count(connection):
    row = connection.execute("SELECT free, updated_at, device FROM count WHERE id = 1").fetchone()
    return dict(row) if row else None


def set_count(connection, free: int, device_id: str = "camera"):
    now = int(time.time())
    connection.execute(
        "INSERT INTO count (id, free, updated_at, device) VALUES (1, ?, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET free = excluded.free, updated_at = excluded.updated_at, "
        "device = excluded.device",
        (free, now, device_id))
    connection.execute(
        "UPDATE devices SET free = ?, updated_at = ? WHERE id = ?",
        (free, now, device_id))
    connection.commit()


def _decode_device(row):
    device = dict(row)
    for name in ("pending", "reported", "status"):
        device[name] = json.loads(device[name]) if device[name] else None
    return device


def get_device(connection, device_id: str = "camera"):
    row = connection.execute("SELECT * FROM devices WHERE id = ?", (device_id,)).fetchone()
    return _decode_device(row) if row else None


def get_devices(connection):
    rows = connection.execute("SELECT * FROM devices").fetchall()
    return {row["id"]: _decode_device(row) for row in rows}


def update_device(connection, device_id: str, **fields):
    """Columns to set for one device; dict values of pending/reported/status are stored as JSON."""
    values = {name: json.dumps(value) if isinstance(value, dict) else value for name, value in fields.items()}
    connection.execute(f"UPDATE devices SET {', '.join(f'{name} = ?' for name in values)} WHERE id = ?",
                       (*values.values(), device_id))
    connection.commit()


def add_log_lines(connection, log: str, uptime_s: int, now: int, device_id: str = "camera"):
    """Stores new "[<uptime s>] text" or (firmware v21, clock set) "[03 Dec 11:12:13] text" (UTC)
    lines of a device log; keeps 30 days."""
    months = "Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split()
    pattern = r'^\[(?:(\d+)|(\d\d) (\w{3}) (\d\d):(\d\d):(\d\d))\] (.+)$'
    for match in re.finditer(pattern, log, re.MULTILINE):
        if match[1]:
            at = now - uptime_s + int(match[1])
        elif match[3] in months:
            year = time.gmtime(now).tm_year
            fields = (int(match[2]), months.index(match[3]) + 1, int(match[4]), int(match[5]), int(match[6]))
            at = calendar.timegm((year, fields[1], fields[0], *fields[2:]))
            if at > now + 86400:  # line from last year, read just after New Year
                at = calendar.timegm((year - 1, fields[1], fields[0], *fields[2:]))
        else:
            continue
        connection.execute("INSERT OR IGNORE INTO log_lines (at, line, device) VALUES (?, ?, ?)",
                           (at, match[0], device_id))
    connection.execute("DELETE FROM log_lines WHERE at < ?", (now - 30 * 86400,))
    connection.commit()


def add_user(connection, email: str, approval_token: str, picture: str | None) -> bool:
    cursor = connection.execute(
        "INSERT INTO users (email, approval_token, picture) VALUES (?, ?, ?) ON CONFLICT(email) DO NOTHING",
        (email, approval_token, picture))
    connection.commit()
    return cursor.rowcount == 1


def approve_user(connection, email: str, approval_token: str | None = None) -> bool:
    sql = "UPDATE users SET authorized = 1, approval_token = NULL WHERE email = ? AND authorized = 0"
    params = [email]
    if approval_token is not None:
        sql += " AND approval_token = ?"
        params.append(approval_token)
    cursor = connection.execute(sql, params)
    connection.commit()
    return cursor.rowcount == 1


def revoke_token(connection, token: str):
    connection.execute("UPDATE users SET token = NULL WHERE token = ?", (token,))
    connection.commit()


def delete_user(connection, email: str):
    connection.execute("DELETE FROM users WHERE email = ?", (email,))
    connection.commit()


def get_user(connection, email: str = None, token: str = None):
    """One user by email or login token; also records the visit as last_seen."""
    column, value = ("email", email) if email else ("token", token)
    row = connection.execute(f"SELECT * FROM users WHERE {column} = ?", (value,)).fetchone()
    if not row:
        return None
    connection.execute("UPDATE users SET last_seen = ? WHERE email = ?", (int(time.time()), row["email"]))
    connection.commit()
    return dict(row)


def get_users(connection, authorized: int):
    return [dict(row) for row in connection.execute(
        "SELECT * FROM users WHERE authorized = ? ORDER BY lower(email)", (authorized,))]


def update_user(connection, email: str, token: str = None, authorized: int = None, picture: str = None):
    fields = {name: value for name, value in
              {"token": token, "authorized": authorized, "picture": picture}.items() if value is not None}
    if fields:
        connection.execute(f"UPDATE users SET {', '.join(f'{name} = ?' for name in fields)} WHERE email = ?",
                           (*fields.values(), email))
        connection.commit()
