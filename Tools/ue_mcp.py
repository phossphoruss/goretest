#!/usr/bin/env python3
"""Tiny CLI client for Unreal 5.9's built-in MCP server (ModelContextProtocol plugin).

Usage:
  ue_mcp.py list                         -> list toolsets
  ue_mcp.py describe Toolset [Toolset..] -> describe toolsets (with schemas)
  ue_mcp.py call Toolset.Tool '{"arg":1}' -> call a tool
  ue_mcp.py py 'python code'             -> run editor Python (if a python tool exists)
"""
import json, sys, urllib.request

PY_TS = "editor_toolset.toolsets.python_scripting.PythonScriptingTools"
URL = "http://127.0.0.1:8000/mcp"
HDR = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}


def _post(body, sid=None):
    h = dict(HDR)
    if sid:
        h["Mcp-Session-Id"] = sid
    req = urllib.request.Request(URL, json.dumps(body).encode(), h)
    with urllib.request.urlopen(req, timeout=600) as r:
        raw = r.read().decode()
        return r.headers.get("Mcp-Session-Id"), (json.loads(raw) if raw.strip() else None)


def session():
    sid, _ = _post({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {
        "protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "ue_mcp_cli", "version": "1"}}})
    _post({"jsonrpc": "2.0", "method": "notifications/initialized"}, sid)
    return sid


def call(tool, args=None, sid=None):
    sid = sid or session()
    _, r = _post({"jsonrpc": "2.0", "id": 2, "method": "tools/call",
                  "params": {"name": tool, "arguments": args or {}}}, sid)
    return r


def main():
    cmd = sys.argv[1]
    if cmd == "list":
        r = call("list_toolsets")
    elif cmd == "describe":
        r = call("describe_toolsets", {"toolset_names": sys.argv[2:], "include_schemas": True})
    elif cmd == "call":
        ts, _, tn = sys.argv[2].rpartition(".")
        a = {"tool_name": tn, "arguments": json.loads(sys.argv[3]) if len(sys.argv) > 3 else {}}
        if ts:
            a["toolset_name"] = ts
        r = call("call_tool", a)
    elif cmd == "py":  # ue_mcp.py py <file.py | -> ; runs editor Python via the official MCP tool
        src = sys.stdin.read() if sys.argv[2] == "-" else open(sys.argv[2]).read()
        r = call("call_tool", {"toolset_name": PY_TS, "tool_name": "execute_python",
                               "arguments": {"script": {"content": src, "language": "Python"}}})
    else:
        raise SystemExit(__doc__)
    res = (r or {}).get("result", r)
    for c in (res or {}).get("content", []) if isinstance(res, dict) else []:
        if c.get("type") == "text":
            print(c["text"])
    if not (isinstance(res, dict) and res.get("content")):
        print(json.dumps(r, indent=1))


if __name__ == "__main__":
    main()
