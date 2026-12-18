#!/usr/bin/env node
/**
 * ViNext v3.1 — Conformal Risk Control (CRC) Gate
 *
 * Implements the exact finite-sample Conformal Risk Control bound
 * (Angelopoulos, Bates, Fisch, Lei & Schuster, ICLR 2024):
 *   For n exchangeable bounded calibration losses L_i in [0, B] (B = 1.0):
 *     R_hat_plus = (sum(L_i) + B) / (n + 1)
 *   Guarantees E[L_{n+1}] <= alpha whenever R_hat_plus <= alpha (under exchangeability).
 *
 * Also computes:
 *   - Exact Clopper-Pearson one-sided (1 - delta) upper confidence bound on binary
 *     hard-failure rate p (k failures in n trials).
 *   - Hoeffding (1 - delta) upper bound on expected bounded loss E[L].
 *   - Calibrated risk threshold lambda_hat across candidate margins.
 *
 * IMPORTANT: This provides a finite-sample probabilistic risk guarantee under
 * exchangeability — NOT an absolute zero-failure guarantee under arbitrary
 * unseen distribution shift.
 */
import fs from 'node:fs';

/* Log-gamma via Lanczos approximation for exact regularized incomplete beta */
function lgamma(z) {
  const g = 7;
  const p = [
    0.99999999999980993, 676.5203681218851, -1259.1392167224028,
    771.32342877765313, -176.61502916214059, 12.507343278686905,
    -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7,
  ];
  if (z < 0.5) return Math.log(Math.PI / Math.sin(Math.PI * z)) - lgamma(1 - z);
  z -= 1;
  let x = p[0];
  for (let i = 1; i < g + 2; i++) x += p[i] / (z + i);
  const t = z + g + 0.5;
  return 0.5 * Math.log(2 * Math.PI) + (z + 0.5) * Math.log(t) - t + Math.log(x);
}

function betacf(a, b, x) {
  const MAXIT = 200;
  const EPS = 3e-12;
  const FPMIN = 1e-30;
  let qab = a + b, qap = a + 1, qam = a - 1;
  let c = 1, d = 1 - (qab * x) / qap;
  if (Math.abs(d) < FPMIN) d = FPMIN;
  d = 1 / d;
  let h = d;
  for (let m = 1; m <= MAXIT; m++) {
    const m2 = 2 * m;
    let aa = (m * (b - m) * x) / ((qam + m2) * (a + m2));
    d = 1 + aa * d; if (Math.abs(d) < FPMIN) d = FPMIN;
    c = 1 + aa / c; if (Math.abs(c) < FPMIN) c = FPMIN;
    d = 1 / d; h *= d * c;
    aa = (-(a + m) * (qab + m) * x) / ((a + m2) * (qap + m2));
    d = 1 + aa * d; if (Math.abs(d) < FPMIN) d = FPMIN;
    c = 1 + aa / c; if (Math.abs(c) < FPMIN) c = FPMIN;
    d = 1 / d;
    const del = d * c;
    h *= del;
    if (Math.abs(del - 1) < EPS) break;
  }
  return h;
}

function betainc(x, a, b) {
  if (x <= 0) return 0;
  if (x >= 1) return 1;
  const bt = Math.exp(lgamma(a + b) - lgamma(a) - lgamma(b) + a * Math.log(x) + b * Math.log(1 - x));
  if (x < (a + 1) / (a + b + 2)) return (bt * betacf(a, b, x)) / a;
  return 1 - (bt * betacf(b, a, 1 - x)) / b;
}

/* Exact one-sided Clopper-Pearson upper confidence bound for k failures in n trials */
function clopperPearsonUpper(k, n, delta) {
  if (n <= 0) return 1.0;
  if (k >= n) return 1.0;
  if (k === 0) return 1.0 - Math.pow(delta, 1.0 / n);
  let lo = k / n, hi = 1.0;
  for (let i = 0; i < 64; i++) {
    const mid = 0.5 * (lo + hi);
    const cdf = 1.0 - betainc(mid, k + 1, n - k); // P(Bin(n, mid) <= k)
    if (cdf > delta) lo = mid; else hi = mid;
  }
  return hi;
}

function readJsonIf(p) {
  if (!p || !fs.existsSync(p)) return null;
  return JSON.parse(fs.readFileSync(p, 'utf8'));
}

function main() {
  const args = process.argv.slice(2);
  let worldPath = null, fuzzPath = null, twinPath = null, driversPath = null, outPath = null;
  let alpha = 0.01, delta = 0.01, maxHard = 0, cpMax = 0.01;
  for (let i = 0; i < args.length; i++) {
    if (args[i] === '--world' && args[i + 1]) worldPath = args[++i];
    else if (args[i] === '--fuzz' && args[i + 1]) fuzzPath = args[++i];
    else if (args[i] === '--twin' && args[i + 1]) twinPath = args[++i];
    else if (args[i] === '--drivers' && args[i + 1]) driversPath = args[++i];
    else if (args[i] === '--out' && args[i + 1]) outPath = args[++i];
    else if (args[i] === '--alpha' && args[i + 1]) alpha = Number(args[++i]);
    else if (args[i] === '--delta' && args[i + 1]) delta = Number(args[++i]);
    else if (args[i] === '--cp-max' && args[i + 1]) cpMax = Number(args[++i]);
    else if (args[i] === '--max-hard-failures' && args[i + 1]) maxHard = Number(args[++i]);
  }

  let n = 0, hard = 0, lossSum = 0.0;
  const sources = {};

  const world = readJsonIf(worldPath);
  if (world) {
    n += Number(world.total_episodes || 0);
    hard += Number(world.hard_failures || 0);
    lossSum += Number(world.loss_sum || 0);
    sources.world_sim = {
      episodes: world.total_episodes,
      hard_failures: world.hard_failures,
      loss_sum: world.loss_sum,
    };
  }

  const fuzz = readJsonIf(fuzzPath);
  if (fuzz) {
    const fn = Number(fuzz.total_cases ?? fuzz.total ?? fuzz.cases ?? 0);
    const fk = Number(fuzz.failed_cases ?? fuzz.divergences ?? fuzz.diffs ?? fuzz.failures ?? 0);
    n += fn;
    hard += fk;
    lossSum += fk;
    sources.diff_fuzz = { cases: fn, failures: fk };
  }

  const twin = readJsonIf(twinPath);
  if (twin && Array.isArray(twin.targets)) {
    let tn = 0, tk = 0;
    for (const t of twin.targets) {
      if (t.status === 'pass') tn++;
      else if (t.status === 'fail') { tn++; tk++; }
      /* skipped_unavailable is honestly NOT counted as a passing trial! */
    }
    n += tn;
    hard += tk;
    lossSum += tk;
    sources.digital_twin = { executed: tn, failures: tk, skipped: twin.targets.length - tn };
  }

  const drv = readJsonIf(driversPath);
  if (drv) {
    const dn = Number(drv.total_cases || 0);
    const dk = Number(drv.total_diffs || 0) + (drv.all_passed === false ? 1 : 0) + (drv.gpl_probe_rejected === false ? 1 : 0);
    n += dn;
    hard += dk;
    lossSum += dk;
    sources.driver_forge = { drivers: drv.forged_drivers || 0, cases: dn, diffs: drv.total_diffs || 0, gpl_rejected: !!drv.gpl_probe_rejected };
  }

  const B = 1.0;
  const empMean = n > 0 ? lossSum / n : 1.0;
  const crcUpper = (lossSum + B) / (n + 1);
  const cpUpper = clopperPearsonUpper(hard, n, delta);
  const hoeffdingUpper = n > 0 ? Math.min(1.0, empMean + Math.sqrt(Math.log(1 / delta) / (2 * n))) : 1.0;

  /* Calibrate minimum safety margin lambda_hat where scaled risk <= alpha */
  const lambdas = [0.0, 0.001, 0.002, 0.005, 0.01, 0.02, 0.05];
  let lambdaHat = null;
  for (const lam of lambdas) {
    const adjLoss = Math.max(0.0, lossSum - lam * n) + hard;
    if ((adjLoss + B) / (n + 1) <= alpha) { lambdaHat = lam; break; }
  }

  const reasons = [];
  if (n === 0) reasons.push('no calibration trials supplied');
  if (hard > maxHard) reasons.push(`hard_failures=${hard} > max=${maxHard}`);
  if (crcUpper > alpha) reasons.push(`crc_upper=${crcUpper.toFixed(6)} > alpha=${alpha}`);
  if (cpUpper > cpMax) reasons.push(`clopper_pearson_upper=${cpUpper.toFixed(6)} > cp_max=${cpMax}`);
  const passed = reasons.length === 0;

  const cert = {
    version: '8.0.0-vinext',
    theorem: 'Conformal Risk Control (Angelopoulos et al., ICLR 2024) + exact Clopper-Pearson UCB',
    guarantee_note: 'Finite-sample probabilistic guarantee E[L_{n+1}] <= alpha under exchangeability (B=1); not absolute zero-failure under arbitrary distribution shift.',
    status: passed ? 'PASS' : 'REJECT',
    parameters: { alpha, delta, cp_max: cpMax, max_hard_failures: maxHard, loss_bound_B: B },
    calibration: {
      n_trials: n,
      hard_failures: hard,
      loss_sum: Number(lossSum.toFixed(6)),
      empirical_mean_loss: Number(empMean.toFixed(8)),
      crc_upper_bound: Number(crcUpper.toFixed(8)),
      clopper_pearson_upper: Number(cpUpper.toFixed(8)),
      hoeffding_upper: Number(hoeffdingUpper.toFixed(8)),
      calibrated_lambda_hat: lambdaHat,
    },
    sources,
    reasons,
  };

  console.log(`[conformal_gate] ${cert.status} | n=${n} hard=${hard} crc_ub=${crcUpper.toFixed(6)} (<= ${alpha}) cp_ub=${cpUpper.toFixed(6)} (99% conf, <= ${cpMax}) lambda_hat=${lambdaHat}`);
  if (!passed) console.error(`[conformal_gate] REJECT reasons: ${reasons.join('; ')}`);

  if (outPath) {
    fs.writeFileSync(outPath, JSON.stringify(cert, null, 2) + '\n');
  }
  if (!passed) process.exit(1);
}

main();
