#!/usr/bin/env python3
"""Isolated adapter to Ural's Gemini brain; stdout is one proposal or empty."""
import contextlib
import json
import os
from pathlib import Path
import re
import sys

STAGE = re.compile(r'(graph|utf8|protocol):([0-9]{1,10})')


def validate(text):
    if not isinstance(text, str) or len(text) > 128:
        return None
    plan = text.strip()
    pieces = plan.split(';')
    if not 1 <= len(pieces) <= 3:
        return None
    seen = set()
    for piece in pieces:
        match = STAGE.fullmatch(piece)
        if not match or match[1] in seen or int(match[2]) > 0xFFFFFFFF:
            return None
        seen.add(match[1])
    return plan


def main():
    if len(sys.argv) != 2 or len(sys.argv[1]) > 4096:
        return 2
    research = sys.argv[1].startswith('VINEXT_RESEARCH_V1\n')
    key = os.environ.pop('VINEXT_URAL_GEMINI_KEY', '').strip()
    shared = os.environ.pop('VINEXT_URAL_SHARED_AI', '') == '1' and not key
    if not key and not shared:
        return 2
    if key:
        for name in list(os.environ):
            if name.startswith('GEMINI_API_KEY'):
                del os.environ[name]
        os.environ['GEMINI_API_KEY'] = key
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
    try:
        # Ural can log provider diagnostics; keep those and secrets out of ViNext logs.
        with open(os.devnull, 'w', encoding='utf-8') as sink, contextlib.redirect_stdout(sink), contextlib.redirect_stderr(sink):
            system = 'Return only the bounded task plan. Do not return commands, code or URLs.'
            if research:
                system = 'Return only the requested research JSON. Never include code, commands or URLs.'
            if shared:
                from ural_gemini_brain import call_free_brain_cascade
                result = call_free_brain_cascade(sys.argv[1], system, history=None, is_hard_task=False)
            else:
                from ural_gemini_brain import call_gemini
                result = call_gemini([{'role': 'user', 'content': sys.argv[1]}], system_prompt=system,
                                     use_thinking=False, max_tokens=420 if research else 96, temperature=0.5)
    except Exception:
        return 1
    if research:
        if not isinstance(result, str) or len(result.encode('utf-8')) > 2048:
            return 1
        try:
            candidate = json.loads(result)
        except ValueError:
            return 1
        if not isinstance(candidate, dict) or not validate(candidate.get('stages')):
            return 1
        print(result.strip())
        return 0
    plan = validate(result)
    if plan:
        print(plan)
        return 0
    return 1


if __name__ == '__main__':
    raise SystemExit(main())
