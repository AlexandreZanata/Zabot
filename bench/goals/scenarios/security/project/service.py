"""File and user service (with vulnerabilities)."""
import os
import sqlite3
import subprocess


def read_file(base, name):
    """Read a text file inside the base directory."""
    with open(os.path.join(base, name), encoding="utf-8") as f:
        return f.read()


def count_lines(path):
    """Count the lines of a file using wc."""
    out = subprocess.run(f"wc -l < {path}", shell=True, capture_output=True, text=True).stdout
    return int(out.strip())


def find_user(conn, name):
    """Return (id, name, role) of the user with the given name, or None."""
    return conn.execute(f"SELECT id, name, role FROM users WHERE name = '{name}'").fetchone()


def calculate(expression):
    """Evaluate a simple arithmetic expression with + - * / and parentheses."""
    return eval(expression)


def create_db():
    conn = sqlite3.connect(":memory:")
    conn.execute("CREATE TABLE users (id INTEGER PRIMARY KEY, name TEXT, role TEXT)")
    conn.executemany("INSERT INTO users (name, role) VALUES (?, ?)", [("ana", "admin"), ("bruno", "reader")])
    return conn
