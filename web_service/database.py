import os
import sqlite3
import time

import appsettings

db_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), appsettings.DB_NAME)


def open_db():
    connection = sqlite3.connect(db_path)
    connection.row_factory = sqlite3.Row
    return connection


def close_db(connection):
    connection.close()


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
        # Single row: the last count the device uploaded and when (Unix time, UTC).
        connection.execute("""
            CREATE TABLE IF NOT EXISTS count (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                free INTEGER NOT NULL,
                updated_at INTEGER NOT NULL
            )
        """)
        connection.commit()
    finally:
        close_db(connection)


def get_count(connection):
    row = connection.execute("SELECT free, updated_at FROM count WHERE id = 1").fetchone()
    return dict(row) if row else None


def set_count(connection, free: int):
    connection.execute(
        "INSERT INTO count (id, free, updated_at) VALUES (1, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET free = excluded.free, updated_at = excluded.updated_at",
        (free, int(time.time())))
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
