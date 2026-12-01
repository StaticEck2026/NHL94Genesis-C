#!/usr/bin/env python3
"""Sends commands to a running Slapshot editor started with --agent-socket.

Usage:
    slapshot_agent.py [--socket PATH] COMMAND [PARAMS_JSON]
    slapshot_agent.py [--socket PATH] --batch FILE     (one {"command": ..., "params": ...} per line)

The socket defaults to $SLAPSHOT_AGENT_SOCKET. Prints each reply as JSON; exits 1 when a
command fails. Example:
    slapshot_agent.py entity.create '{"name": "Player", "components": {"SpriteRenderer": {}}}'
"""
import argparse
import json
import os
import socket
import sys


def send(sock_file, sock, request):
    sock.sendall((json.dumps(request) + "\n").encode("utf-8"))
    line = sock_file.readline()
    if not line:
        raise ConnectionError("the editor closed the connection")
    return json.loads(line)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--socket", default=os.environ.get("SLAPSHOT_AGENT_SOCKET"))
    parser.add_argument("--batch", help="file with one JSON request per line")
    parser.add_argument("command", nargs="?")
    parser.add_argument("params", nargs="?", default="{}")
    args = parser.parse_args()

    if not args.socket:
        parser.error("give --socket or set SLAPSHOT_AGENT_SOCKET")
    if not args.batch and not args.command:
        parser.error("give a command or --batch")

    if args.batch:
        with open(args.batch, encoding="utf-8") as batch:
            requests = [json.loads(line) for line in batch if line.strip()]
    else:
        try:
            params = json.loads(args.params)
        except json.JSONDecodeError as error:
            parser.error(f"PARAMS_JSON is not valid JSON: {error}")
        requests = [{"command": args.command, "params": params}]

    failed = False
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
        sock.connect(args.socket)
        with sock.makefile("r", encoding="utf-8") as sock_file:
            for request in requests:
                reply = send(sock_file, sock, request)
                print(json.dumps(reply, indent=1))
                failed |= not reply.get("ok", False)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
