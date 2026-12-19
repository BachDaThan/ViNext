#!/usr/bin/env node
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';

const limit = 131072; // Same 128 KiB gate as tests/verify_bootstrap.sh.
try {
  const dir = process.argv[2] ?? 'build';
  const stages = [1, 2, 3].map(stage => {
    const bytes = readFileSync(join(dir, `genesis_stage${stage}`));
    return { stage, bytes: bytes.length, sha256: createHash('sha256').update(bytes).digest('hex') };
  });
  const identical = stages.every(s => s.sha256 === stages[0].sha256);
  const passed = identical && stages.every(s => s.bytes > 0 && s.bytes <= limit);
  const source = execFileSync('git', ['rev-parse', 'HEAD'], { encoding: 'utf8' }).trim();
  const trackedChanges = execFileSync('git', ['status', '--porcelain', '--untracked-files=no'], { encoding: 'utf8' }).length > 0;
  console.log(JSON.stringify({ version: 1, source, trackedChanges, limit, identical, passed, stages }, null, 2));
  if (!passed) process.exitCode = 1;
} catch (err) {
  console.error(`Bootstrap evidence unavailable: ${err.message}`);
  process.exitCode = 2;
}
