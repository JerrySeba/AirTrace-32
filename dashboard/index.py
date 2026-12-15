"""Entrypoint for Vercel, which looks for a FastAPI `app` in index.py.

Locally, run `uvicorn server.app:app` instead (see README).
"""

from server.app import app  # noqa: F401
