<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# MCP server

The box speaks the Model Context Protocol at `POST /mcp` ("Streamable HTTP", stateless, responses as JSON).
AI assistants such as Claude can use it to read the state, edit the queue and wake a PC for a
specific system.

## Connect it

Claude Code:

    claude mcp add --transport http --scope user bootbox http://<box>/mcp

Other clients: transport "Streamable HTTP", address `http://<box>/mcp`, no authentication. The box rejects requests
with a foreign `Origin` header (protection against web pages in the browser).

## Tools

| Tool | Purpose |
|---|---|
| `status` | state of all PCs (or of one with `pc`) as text |
| `start` | `os`, `immediate` (default true): PC off: wake for exactly this system, queue stays. PC on: position 1 |
| `cancel` | cancel a running countdown |
| `queue_set` | replace the queue with `queue` (list of system IDs) |
| `queue_insert` | `os`, `position` (1 = next start, none = at the end) |
| `queue_remove` | `position` |
| `queue_move` | `from`, `to` (positions) |

Every tool takes `pc` (name of the PC, e.g. `"Workbench"`, or number); without it the first PC applies. The
allowed IDs for `os` are listed in the schema. Every answer ends with the current state of the PC as text. The instructions that the server sends at `initialize`
name the PCs, their systems and the rule of the queue.

## The one rule for assistants

If you need a PC for work under a specific system (e.g. GPU work under Windows), call `start`
with that system. A raw Wake-on-LAN from outside, on the other hand, uses up position 1 of the queue.
