import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { mkdtemp, mkdir, writeFile, readFile, rm } from 'node:fs/promises';
import { setTimeout as delay } from 'node:timers/promises';
import path from 'node:path';
import { tmpdir } from 'node:os';

const exec = promisify(execFile);

export function swarmWorker(id = '0', role = 'balanced') {
  // Space settings may preserve whitespace or an explicitly empty variable.
  id = id.trim() || '0';
  role = role.trim().toLowerCase() || 'balanced';
  if (!/^(0|[1-9][0-9]{0,2})$/.test(id) || Number(id) > 255)
    throw new Error('Invalid WORKER_ID in Space Settings: enter a number from 0 to 255 (e.g. 0), without quotes or WORKER_ID=.');
  if (!['balanced', 'fast', 'deep'].includes(role))
    throw new Error('Invalid WORKER_ROLE in Space Settings: enter balanced, fast, or deep (e.g. fast), without quotes or WORKER_ROLE=.');
  const worker = Number(id);
  return { id: worker, role, seed(cycle, time) {
    // Distinct worker IDs own disjoint 24-bit seed subspaces.
    return ((worker * 0x1000000) + (((cycle * 104729) ^ time) & 0xffffff)) >>> 0;
  } };
}

export async function publishReceiptPair({ remote, branch, tag, shard, receipt, token, retries = 5 }) {
  if (!/^[A-Za-z0-9_-]{1,120}$/.test(tag) || !/^[A-Za-z0-9][A-Za-z0-9_./-]{0,127}$/.test(branch) ||
      !Buffer.isBuffer(shard) || !Buffer.isBuffer(receipt)) throw new Error('invalid receipt publication');
  const env = { ...process.env, GIT_TERMINAL_PROMPT: '0', GIT_EDITOR: 'true', GIT_CONFIG_NOSYSTEM: '1',
    GIT_CONFIG_GLOBAL: '/dev/null', GIT_CONFIG_COUNT: '0', LC_ALL: 'C' };
  for (const name of ['GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE', 'GIT_CONFIG_PARAMETERS', 'GIT_SSH_COMMAND']) delete env[name];
  if (token) {
    if (!/^https:\/\/github\.com\/[A-Za-z0-9_.-]+\/[A-Za-z0-9_.-]+\.git$/.test(remote) || /[\r\n]/.test(token))
      throw new Error('invalid authenticated receipt remote');
    env.GIT_CONFIG_COUNT = '1';
    env.GIT_CONFIG_KEY_0 = 'http.https://github.com/.extraheader';
    env.GIT_CONFIG_VALUE_0 = `Authorization: Basic ${Buffer.from(`x-access-token:${token}`).toString('base64')}`;
  }
  const temp = await mkdtemp(path.join(tmpdir(), 'vinext-swarm-'));
  const git = (...args) => exec('git', ['-c', 'user.name=ViNext Swarm', '-c', 'user.email=vinext-swarm@users.noreply.github.com',
    ...args], { cwd: temp, env, timeout: 45000, maxBuffer: 256 * 1024 });
  try {
    await git('check-ref-format', '--branch', branch);
    await git('clone', '--quiet', '--depth', '1', '--single-branch', '--branch', branch, '--', remote, '.');
    await mkdir(path.join(temp, 'receipts_inbox'), { recursive: true });
    const files = [[`receipts_inbox/${tag}.shard`, shard], [`receipts_inbox/${tag}.receipt`, receipt]];
    let existing = 0;
    for (const [relative, data] of files) {
      try {
        const old = await readFile(path.join(temp, relative));
        if (!old.equals(data)) throw new Error('receipt filename collision');
        existing++;
      } catch (err) {
        if (err.code !== 'ENOENT') throw err;
      }
    }
    if (existing === files.length) return { attempts: 0 };
    if (existing) throw new Error('incomplete receipt pair already exists remotely');
    for (const [relative, data] of files) await writeFile(path.join(temp, relative), data, { flag: 'wx' });
    await git('add', '--', ...files.map(([name]) => name));
    await git('commit', '-m', `chore(inbox): verified SLH-DSA evolution receipt ${tag}`);
    for (let attempt = 0; attempt < retries; ++attempt) {
      try {
        await git('push', 'origin', `HEAD:refs/heads/${branch}`);
        return { attempts: attempt + 1 };
      } catch (err) {
        if (attempt + 1 === retries || !/non-fast-forward|fetch first|cannot lock ref|stale info/i.test(err.stderr ?? ''))
          throw new Error('receipt push failed');
        await delay(200 * 2 ** attempt + Math.floor(Math.random() * 100));
        try { await git('pull', '--rebase', 'origin', branch); }
        catch { throw new Error('receipt rebase failed; no files overwritten'); }
      }
    }
    throw new Error('receipt retry budget exhausted');
  } catch (err) {
    // Child process errors may include details not suitable for daemon status.
    if (err.stderr !== undefined) throw new Error('receipt git operation failed');
    throw err;
  } finally {
    await rm(temp, { recursive: true, force: true });
  }
}
