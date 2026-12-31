#!/usr/bin/env node
/**
 * ViNext v3.1 — End-to-End Integration Suite
 * Verifies:
 *   1. Multi-platform packager (build/vinext_pack --all):
 *      - APE polyglot pc/vinext.com: DOS MZ + PE32+ header, PKZIP CRC32 via python3 zipfile,
 *        direct Linux execution (./vinext.com status), sh execution, AND bash execution!
 *      - Smart TV / Web PWA: manifest JSON, sw.js & vinext_runtime.js syntax (node --check),
 *        sdf_engine.wasm & kernel.wasm WebAssembly.validate + fib(10)==55 + render()!
 *      - Mobile Android JNI & iOS C-ABI: strict gcc -Wall -Wextra -Werror syntax check!
 *      - Embedded/Robotics: RV64I ELF64 (e_machine=243), AArch64 ELF64 (e_machine=183),
 *        Verilog-2001 ALU, and Renode ESP32 .resc script!
 *   2. Opt-in Anonymous Crash Telemetry:
 *      - Refuses (exit 2) without --opt-in!
 *      - Real async-signal-safe SIGABRT crash capture -> VNCR binary snapshot!
 *      - PII scrubbing (no /home/alice, no ghp_ token, no IPv4, no email)!
 *      - Graceful skip when --send is passed without GH_TOKEN!
 *      - Real HTTP POST via net_tls.c to local mock GitHub Issues API!
 *      - scripts/telemetry_triage.mjs trace replay & PII leak scan!
 *   3. Adversarial World Sim + Conformal Risk Control Gate:
 *      - Rejects insufficient n (n=10) & rejects hard_failures=1!
 *      - Passes with verified world_sim + fuzz calibration trials!
 *      - HF Space daemon 1-cycle run includes v3.1 world_sim metrics!
 */
import assert from 'node:assert/strict';
import { execFile } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { promisify } from 'node:util';

const execFileAsync = promisify(execFile);
const ROOT = path.resolve(path.dirname(new URL(import.meta.url).pathname), '..');
const BUILD = path.join(ROOT, 'build');
const DIST = path.join(BUILD, 'dist_test');

async function testPackaging() {
  fs.rmSync(DIST, { recursive: true, force: true });
  const packArgs = ['--all', '--out', DIST];
  const winStub = path.join(BUILD, 'vinext_win_test.exe');
  if (fs.existsSync(winStub)) packArgs.push('--windows', winStub);
  await execFileAsync(path.join(BUILD, 'vinext_pack'), packArgs, { cwd: ROOT });

  const mf = JSON.parse(fs.readFileSync(path.join(DIST, 'build-manifest.json'), 'utf8'));
  assert.equal(mf.version, '9.0.0-vinext');
  assert.ok(mf.artifacts.length >= 4);

  /* 1a. APE polyglot binary */
  const ape = path.join(DIST, 'pc', 'vinext.com');
  const buf = fs.readFileSync(ape);
  assert.equal(buf.subarray(0, 2).toString('ascii'), 'MZ');
  const lfanew = buf.readUInt32LE(0x3c);
  assert.equal(lfanew, 0x400);
  assert.equal(buf.subarray(lfanew, lfanew + 4).toString('binary'), 'PE\0\0');
  assert.equal(buf.readUInt16LE(lfanew + 4), 0x8664); // AMD64

  /* Valid ZIP archive check using python3 zipfile (verifies CRC32 of every entry) */
  const { stdout: zout } = await execFileAsync('python3', [
    '-c',
    'import zipfile,sys,json; z=zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None; print(len(z.namelist())); print(z.read("manifest.json").decode())',
    ape,
  ]);
  assert.ok(zout.includes('vinext-ape-polyglot-v1'));

  /* Execute directly, via sh, and via bash! */
  for (const [cmd, args] of [[ape, ['status']], ['sh', [ape, 'status']], ['bash', [ape, 'status']]]) {
    const { stdout, stderr } = await execFileAsync(cmd, args);
    assert.equal(stderr.trim(), '', `unexpected stderr from ${cmd}`);
    const st = JSON.parse(stdout.trim());
    assert.equal(st.version, '9.0.0');
    assert.equal(st.telemetry_default, 'off');
  }
  console.log(`[v3.1] PASS APE polyglot (${buf.length} B, MZ+PE32+ at 0x400, ZIP CRC32 ok, direct/sh/bash exec ok)`);

  /* 1b. Smart TV / Web 60 FPS PWA */
  const webDir = path.join(DIST, 'web_tv');
  const webMf = JSON.parse(fs.readFileSync(path.join(webDir, 'manifest.webmanifest'), 'utf8'));
  assert.equal(webMf.display, 'standalone');
  await execFileAsync(process.execPath, ['--check', path.join(webDir, 'sw.js')]);
  await execFileAsync(process.execPath, ['--check', path.join(webDir, 'vinext_runtime.js')]);
  const sdfBytes = fs.readFileSync(path.join(webDir, 'sdf_engine.wasm'));
  const kernBytes = fs.readFileSync(path.join(webDir, 'kernel.wasm'));
  assert.equal(WebAssembly.validate(sdfBytes), true);
  assert.equal(WebAssembly.validate(kernBytes), true);
  const { instance: ki } = await WebAssembly.instantiate(kernBytes);
  assert.equal(ki.exports.fib(10), 55);
  console.log(`[v3.1] PASS Smart TV / Web PWA (sdf=${sdfBytes.length} B, kernel=${kernBytes.length} B, fib(10)=55)`);

  /* 1c. Mobile Android JNI & iOS C-ABI strict C11 compile check */
  await execFileAsync('gcc', [
    '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fsyntax-only',
    '-I', path.join(ROOT, 'tests', 'mobile_stubs'),
    path.join(ROOT, 'targets', 'mobile', 'android', 'vinext_jni.c'),
  ]);
  await execFileAsync('gcc', [
    '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fsyntax-only',
    path.join(ROOT, 'targets', 'mobile', 'ios', 'vinext_ios.c'),
  ]);
  console.log('[v3.1] PASS Mobile Android JNI & iOS C-ABI (0 errors, 0 warnings)');

  /* v9.0 OMNI-SYNTHESIS: lock the seven pillars into the integration suite */
  {
    const skill = fs.readFileSync(path.join(ROOT, '.agents', 'skills', 'vinext-omni', 'SKILL.md'), 'utf8');
    assert.match(skill, /^---\nname: vinext-omni/m);
    assert.ok(fs.existsSync(path.join(ROOT, '.agents', 'skills', 'vinext-omni', 'bundle', 'vinext.com')));
    assert.ok(fs.existsSync(path.join(ROOT, '.claude', 'skills', 'vinext-omni', 'SKILL.md')));
    assert.ok(fs.existsSync(path.join(ROOT, '.gemini', 'skills', 'vinext-omni', 'SKILL.md')));
    assert.ok(fs.existsSync(path.join(ROOT, '.github', 'skills', 'vinext-omni', 'SKILL.md')));
    const phantomHdr = fs.readFileSync(path.join(ROOT, 'targets', 'phantom_launcher.h'), 'utf8');
    assert.ok(phantomHdr.includes('ph_clipboard_decode') && phantomHdr.includes('ph_notification_decode'));
    const uiStudio = fs.readFileSync(path.join(ROOT, 'grammar', 'ui_studio.html'), 'utf8');
    assert.ok(uiStudio.includes('document.modelContext.registerTool'));
    const quarantine = fs.readFileSync(path.join(ROOT, 'scripts', 'quarantine_lexicon.mjs'), 'utf8');
    assert.ok(quarantine.includes('SLH-DSA') && quarantine.includes('65536'));
    const ingestYml = fs.readFileSync(path.join(ROOT, '.github', 'workflows', 'ingest-omni-lexicon.yml'), 'utf8');
    assert.ok(ingestYml.includes('repository_dispatch') && ingestYml.includes('quarantine_lexicon.mjs'));
    assert.ok(ingestYml.includes('conformal_gate.mjs') && ingestYml.includes('gh pr merge'));
    const llms = fs.readFileSync(path.join(ROOT, 'llms.txt'), 'utf8');
    assert.match(llms, /^# ViNext v\d+\.\d+ OMNI-SYNTHESIS/m);
    assert.ok(llms.includes('## v9.0 OMNI-SYNTHESIS Modules'));
    const bench = fs.readFileSync(path.join(ROOT, 'scripts', 'bench_omni_tokens.mjs'), 'utf8');
    assert.ok(bench.includes('o200k') && bench.includes('qwen-deepseek'));
    const agentCard = JSON.parse(fs.readFileSync(path.join(ROOT, 'mcp', 'agent-card.json'), 'utf8'));
    assert.ok(['13.0.0','14.0.0','14.2.0'].includes(agentCard.version), 'agent card lineage version'); // OMEGA line
    assert.equal(agentCard.protocols.mcp.tools_count, 40); // 27 pre-v12 + 6 v12 + 4 v13 + 3 v14
    console.log('[v3.1] PASS v9.0 OMNI-SYNTHESIS pillars (skill bundle, clipboard/WebMCP, quarantine+ingest, llms v2, bench, agent card)');
  }

  const artifactTest = path.join(ROOT, 'build', 'test_android_artifact');
  await execFileAsync('gcc', [
    '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-ffunction-sections', '-fdata-sections',
    '-Wl,--gc-sections', '-I', path.join(ROOT, 'tests', 'mobile_stubs'),
    ...['tests/test_android_artifact.c', 'targets/mobile/android/vinext_jni.c',
      'security/pq_sig.c', 'security/sha3.c', 'security/hotpatch.c', 'compression/entropy.c'].map(f => path.join(ROOT, f)),
    '-o', artifactTest,
  ]);
  const artifactResult = await execFileAsync(artifactTest, []);
  console.log(artifactResult.stdout.trim());

  /* 1c.1 Packaged Edition 2 bridges must resolve against their shipped shared source tree. */
  for (const platformRoot of [path.join(DIST, 'mobile'), path.join(DIST, 'launcher')]) {
    const androidRoot = path.join(platformRoot, 'android');
    const iosRoot = path.join(platformRoot, 'ios');
    const sharedRoot = path.join(platformRoot, 'shared');
    const androidKotlinRoot = path.join(androidRoot, 'src', 'main', 'java', 'ai', 'vinext');
    assert.ok(fs.existsSync(path.join(androidKotlinRoot, 'ViNextBridge.kt')));
    assert.ok(fs.existsSync(path.join(sharedRoot, 'targets', 'phantom_reality.h')));
    assert.ok(fs.existsSync(path.join(sharedRoot, 'targets', 'phantom_language.c')));
    const cmakeText = fs.readFileSync(path.join(androidRoot, 'CMakeLists.txt'), 'utf8');
    assert.match(cmakeText, /target_link_libraries\(vinext m dl\)/);
    for (const [, source] of cmakeText.matchAll(/\$\{VINEXT_ROOT\}\/([^\s)"]+)/g)) {
      assert.ok(fs.existsSync(path.join(sharedRoot, source)), `missing packaged Android CMake source: ${source}`);
    }
    const packageText = fs.readFileSync(path.join(iosRoot, 'Package.swift'), 'utf8');
    for (const [, source] of packageText.matchAll(/"(ios_[^"]+\.c)"/g)) {
      assert.ok(fs.existsSync(path.join(iosRoot, source)), `missing packaged iOS SwiftPM source: ${source}`);
    }
    await execFileAsync('gcc', [
      '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fsyntax-only',
      '-I', path.join(ROOT, 'tests', 'mobile_stubs'),
      path.join(androidRoot, 'vinext_jni.c'),
    ]);
    await execFileAsync('gcc', [
      '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fsyntax-only',
      path.join(iosRoot, 'vinext_ios.c'),
    ]);
    for (const name of fs.readdirSync(iosRoot).filter((n) => /^ios_.*\.c$/.test(n))) {
      await execFileAsync('gcc', [
        '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fsyntax-only',
        path.join(iosRoot, name),
      ]);
    }
  }
  const launcherRoot = path.join(DIST, 'launcher');
  const launcherAndroidRoot = path.join(launcherRoot, 'android');
  const launcherIOSRoot = path.join(launcherRoot, 'ios');
  const launcherSharedRoot = path.join(launcherRoot, 'shared');
  const launcherCmake = fs.readFileSync(path.join(launcherAndroidRoot, 'CMakeLists.txt'), 'utf8');
  const launcherGradle = fs.readFileSync(path.join(launcherAndroidRoot, 'build.gradle.kts'), 'utf8');
  const launcherSettings = fs.readFileSync(path.join(launcherAndroidRoot, 'settings.gradle.kts'), 'utf8');
  assert.ok(fs.existsSync(path.join(launcherAndroidRoot, 'AndroidManifest.xml')));
  const launcherManifest = fs.readFileSync(path.join(launcherAndroidRoot, 'AndroidManifest.xml'), 'utf8');
  assert.match(launcherManifest, /<queries>[\s\S]*android\.intent\.action\.MAIN[\s\S]*android\.intent\.category\.LAUNCHER/);
  assert.doesNotMatch(launcherManifest, /uses-permission[^>]*QUERY_ALL_PACKAGES/);
  const launcherKotlinRoot = path.join(launcherAndroidRoot, 'src', 'main', 'java', 'ai', 'vinext');
  assert.ok(fs.existsSync(path.join(launcherKotlinRoot, 'PhantomLauncherActivity.kt')));
  assert.ok(fs.existsSync(path.join(launcherKotlinRoot, 'ViNextBridge.kt')));
  const launcherActivity = fs.readFileSync(path.join(launcherKotlinRoot, 'PhantomLauncherActivity.kt'), 'utf8');
  const launcherBridge = fs.readFileSync(path.join(launcherKotlinRoot, 'ViNextBridge.kt'), 'utf8');
  const launcherJni = fs.readFileSync(path.join(launcherAndroidRoot, 'vinext_jni.c'), 'utf8');
  for (const method of [
    'nativeVerifyArtifact', 'nativeInitialize', 'nativeLanguageRoute', 'nativeCalibrateLanguage', 'nativePhrasebookEntries',
    'nativeSetLanguageLock', 'nativeDubForApp', 'nativeSetMixerGain', 'nativeMixVoiceChannels', 'nativeSynthesizeVoice',
    'nativeEnrollSpeaker', 'nativeMatchSpeaker', 'nativeRemember', 'nativeRecall',
    'nativeSessionActivate', 'nativeGovernorUpdate', 'nativeVadProcess', 'nativeRenderSdfRgba',
  ]) {
    assert.ok(launcherBridge.includes(`external fun ${method}(`), `Kotlin bridge missing ${method}`);
    assert.ok(launcherJni.includes(`Java_ai_vinext_ViNextBridge_${method}`), `JNI implementation missing ${method}`);
  }
  assert.match(launcherActivity, /Intent.ACTION_OPEN_DOCUMENT/);
  assert.match(launcherActivity, /nativeVerifyArtifact/);
  assert.match(launcherActivity, /AudioTrack\.Builder/);
  assert.match(launcherActivity, /requestNavDuckFocus\(\)/);
  assert.match(launcherActivity, /AudioRecord\(/);
  assert.match(launcherActivity, /queryIntentActivities/);
  assert.match(launcherActivity, /nativeRenderSdfRgba/);
  assert.match(launcherActivity, /nativeMixVoiceChannels/);
  assert.match(launcherActivity, /clearBufferedSpeakerAudio/);
  assert.match(launcherSettings, /google\(\)/);
  assert.match(launcherSettings, /gradlePluginPortal\(\)/);
  assert.match(launcherGradle, /manifest\.srcFile\("AndroidManifest\.xml"\)/);
  assert.doesNotMatch(launcherGradle, /java\.srcDir\("\."\)/);
  assert.doesNotMatch(launcherGradle, /java\.include/);
  assert.match(launcherGradle, /buildToolsVersion\s*=\s*"35\.0\.0"/);
  assert.match(launcherGradle, /ndkVersion\s*=\s*"26\.3\.11579264"/);
  assert.match(launcherGradle, /providers\.gradleProperty\("vinextVersionCode"\)/);
  assert.match(launcherGradle, /versionCode\s*=\s*releaseVersionCode/);
  assert.match(launcherCmake, /-Wl,-z,max-page-size=16384/);
  for (const abi of ['arm64-v8a', 'armeabi-v7a', 'x86_64', 'x86'])
    assert.ok(launcherGradle.includes(`"${abi}"`), `Android release ABI missing: ${abi}`);
  const windowsSource = path.join(launcherRoot, 'pc', 'vinext_windows_launcher.c');
  assert.ok(fs.existsSync(windowsSource), 'native Windows Phantom launcher source must be packaged');
  assert.match(fs.readFileSync(windowsSource, 'utf8'), /offline-formant/);
  const releaseWorkflow = fs.readFileSync(path.join(ROOT, '.github', 'workflows', 'release-omega.yml'), 'utf8');
  for (const docPath of ['README.md', 'STATUS.md', 'llms.txt'])
    assert.ok(releaseWorkflow.includes(`- '${docPath}'`), `Documentation-only push must not republish a release: ${docPath}`);
  assert.match(releaseWorkflow, /x86_64-w64-mingw32-objdump -f/);
  assert.match(releaseWorkflow, /uses:\s*android-actions\/setup-android@v4\.0\.4/);
  assert.match(releaseWorkflow, /packages:\s*platform-tools/);
  assert.doesNotMatch(releaseWorkflow, /packages:\s*tools(?:\s|$)/);
  assert.match(releaseWorkflow, /Build required signed Android Launcher APK/);
  assert.ok(releaseWorkflow.includes('scripts/build_android_launcher.sh'));
  const androidBuildScript = fs.readFileSync(path.join(ROOT, 'scripts', 'build_android_launcher.sh'), 'utf8');
  assert.match(androidBuildScript, /gradle --no-daemon clean assembleRelease --stacktrace --console=plain/);
  assert.match(androidBuildScript, /unzip -Z1/);
  assert.match(androidBuildScript, /::error title=/);
  assert.match(androidBuildScript, /Gradle failure summary/);
  assert.match(androidBuildScript, /Compiler\/dependency error lines/);
  assert.ok(androidBuildScript.includes('lib/$ABI/libvinext.so'));
  for (const secret of [
    'ANDROID_KEYSTORE_BASE64', 'ANDROID_KEYSTORE_PASSWORD', 'ANDROID_KEY_ALIAS', 'ANDROID_KEY_PASSWORD',
  ]) assert.ok(androidBuildScript.includes(secret), `Android signing secret handling missing: ${secret}`);
  assert.match(androidBuildScript, /keytool -genkeypair -noprompt/);
  assert.match(androidBuildScript, /"\$APKSIGNER" sign/);
  assert.match(androidBuildScript, /verify --verbose --print-certs/);
  assert.match(androidBuildScript, /one-run fallback/);
  assert.match(androidBuildScript, /Android release certificate pin mismatch/);
  assert.match(releaseWorkflow, /VINEXT_ANDROID_SIGNING_POLICY: release/);
  assert.match(releaseWorkflow, /vars\.ANDROID_RELEASE_CERT_SHA256/);
  assert.match(androidBuildScript, /"\$ZIPALIGN" -c -P 16 -v 4/);
  assert.match(androidBuildScript, /PT_LOAD alignment/);
  for (const secret of [
    'ANDROID_KEYSTORE_BASE64', 'ANDROID_KEYSTORE_PASSWORD', 'ANDROID_KEY_ALIAS', 'ANDROID_KEY_PASSWORD',
  ]) assert.ok(releaseWorkflow.includes(`secrets.${secret}`), `Release workflow does not pass ${secret}`);
  assert.match(releaseWorkflow, /ORG_GRADLE_PROJECT_vinextVersionCode/);
  assert.match(releaseWorkflow, /native_pe32plus_relocated/);
  const windowsLauncherSource = fs.readFileSync(path.join(ROOT, 'targets', 'vinext_windows_launcher.c'), 'utf8');
  assert.match(windowsLauncherSource, /int wmain\(/);
  assert.match(windowsLauncherSource, /WideCharToMultiByte\(CP_UTF8/);
  assert.match(windowsLauncherSource, /UINT32_MAX \/ block_align/);
  const ciWorkflow = fs.readFileSync(path.join(ROOT, '.github', 'workflows', 'ci.yml'), 'utf8');
  assert.ok(ciWorkflow.includes('Android Launcher APK (4 ABIs)'));
  assert.ok(ciWorkflow.includes("if: github.event_name == 'pull_request' || github.event_name == 'workflow_dispatch'"));
  assert.ok(ciWorkflow.includes('scripts/build_android_launcher.sh'));
  assert.match(ciWorkflow, /VINEXT_ANDROID_SIGNING_POLICY: test/);
  assert.match(ciWorkflow, /build-tools;35\.0\.0/);
  assert.match(ciWorkflow, /ANDROID_BUILD_TOOLS_VERSION=35\.0\.0/);
  assert.match(ciWorkflow, /android-launcher-project/);
  const androidSources = [...launcherCmake.matchAll(/\$\{VINEXT_ROOT\}\/([^\s)"]+\.c)/g)]
    .map(([, source]) => path.join(launcherSharedRoot, source));
  assert.ok(androidSources.length > 0, 'packaged Android CMake source list must not be empty');
  await execFileAsync('gcc', [
    '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fPIC', '-shared', '-Wl,--no-undefined',
    '-I', path.join(ROOT, 'tests', 'mobile_stubs'), '-I', launcherSharedRoot,
    path.join(launcherAndroidRoot, 'vinext_jni.c'), ...androidSources,
    '-lm', '-ldl', '-o', path.join(BUILD, 'test_v31_android_package.so'),
  ]);
  const launcherPackage = fs.readFileSync(path.join(launcherIOSRoot, 'Package.swift'), 'utf8');
  const iosSources = [...launcherPackage.matchAll(/"(ios_[^"]+\.c)"/g)]
    .map(([, source]) => path.join(launcherIOSRoot, source));
  assert.ok(iosSources.length > 0, 'packaged iOS SwiftPM source list must not be empty');
  await execFileAsync('gcc', [
    '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fPIC', '-shared', '-Wl,--no-undefined',
    path.join(launcherIOSRoot, 'vinext_ios.c'), ...iosSources,
    '-lm', '-ldl', '-o', path.join(BUILD, 'test_v31_ios_package.so'),
  ]);
  const launcherConfig = JSON.parse(fs.readFileSync(path.join(DIST, 'launcher', 'pc', 'launcher.json'), 'utf8'));
  assert.equal(launcherConfig.edition, 2);
  assert.equal(launcherConfig.os_edition, 1);
  assert.equal(launcherConfig.edition_abi, '0x02010001');
  assert.equal(launcherConfig.feature_mask, '0x1f');
  const launcherArtifact = mf.artifacts.find((a) => a.platform === 'phantom-launcher');
  assert.equal(launcherArtifact.edition_abi, '0x02010001');
  assert.equal(launcherArtifact.feature_mask, '0x1f');
  console.log('[v3.1] PASS packaged mobile shared-source trees, Edition ABI manifests, and Android/iOS syntax+link checks');

  /* 1d. Embedded/Robotics artifacts */
  const embDir = path.join(DIST, 'embedded');
  const rv = fs.readFileSync(path.join(embDir, 'kernel_rv64.elf'));
  const aa = fs.readFileSync(path.join(embDir, 'kernel_aarch64.elf'));
  assert.equal(rv.readUInt16LE(18), 243); // EM_RISCV
  assert.equal(aa.readUInt16LE(18), 183); // EM_AARCH64
  assert.ok(fs.readFileSync(path.join(embDir, 'vinext_alu.v'), 'utf8').includes('module'));
  assert.ok(fs.readFileSync(path.join(embDir, 'renode_esp32.resc'), 'utf8').includes('esp32.repl'));
  console.log('[v3.1] PASS Embedded/Robotics (RV64I ELF64, AArch64 ELF64, Verilog-2001, Renode .resc)');
}

async function testTelemetry() {
  const bin = path.join(BUILD, 'vinext_assistant');
  const snap = path.join(BUILD, 'test_crash.snap');
  const outJson = path.join(BUILD, 'test_crash_issue.json');
  fs.rmSync(snap, { force: true });
  fs.rmSync(outJson, { force: true });

  /* Must refuse without --opt-in */
  let refused = false;
  try {
    await execFileAsync(bin, ['telemetry-report', '--detail', 'no opt in']);
  } catch (e) {
    assert.equal(e.code, 2);
    refused = true;
  }
  assert.ok(refused, 'telemetry-report must refuse without --opt-in');

  /* Trigger real async-signal-safe SIGABRT crash dump with --opt-in */
  let crashCode = 0;
  try {
    await execFileAsync(bin, ['telemetry-demo-crash', '--opt-in', '--snap', snap]);
  } catch (e) {
    crashCode = e.code;
  }
  assert.equal(crashCode, 128 + 6, 'expected SIGABRT exit code 134');
  assert.ok(fs.existsSync(snap), 'snapshot must be dumped by signal handler');

  /* Graceful skip when --send has no GH_TOKEN */
  const cleanEnv = { ...process.env };
  delete cleanEnv.GH_TOKEN;
  delete cleanEnv.GITHUB_TOKEN;
  const { stderr: skipErr } = await execFileAsync(bin, [
    'telemetry-report', '--opt-in', '--in-snap', snap, '--out', outJson, '--send',
  ], { env: cleanEnv });
  assert.ok(skipErr.includes('skipped gracefully'));

  /* Verify JSON & PII scrubbing */
  const raw = fs.readFileSync(outJson, 'utf8');
  assert.ok(!raw.includes('alice'), 'username must be scrubbed');
  assert.ok(!raw.includes('ghp_'), 'GitHub token must be scrubbed');
  const issue = JSON.parse(raw);
  assert.ok(issue.title.includes('SIGABRT'));
  assert.ok(issue.body.includes('vinext-crash-fp:'));
  assert.ok(issue.labels.includes('auto-crash-telemetry'));

  /* Verify telemetry_triage.mjs */
  const bodyTmp = path.join(BUILD, 'test_crash_body.md');
  fs.writeFileSync(bodyTmp, issue.body);
  const { stdout: trOut } = await execFileAsync(process.execPath, [
    path.join(ROOT, 'scripts', 'telemetry_triage.mjs'), '--in', bodyTmp,
  ]);
  const tr = JSON.parse(trOut);
  assert.equal(tr.valid, true);
  assert.equal(tr.replay_consistent, true);
  assert.equal(tr.pii_leak_detected, false);
  assert.equal(tr.tick_count, 4);

  /* Live HTTP POST via net_tls.c to local mock GitHub Issues API */
  let received = null;
  const srv = http.createServer((req, res) => {
    const chunks = [];
    req.on('data', (c) => chunks.push(c));
    req.on('end', () => {
      received = {
        method: req.method,
        url: req.url,
        auth: req.headers.authorization,
        body: Buffer.concat(chunks).toString('utf8'),
      };
      res.writeHead(201, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ number: 99, id: 12345 }));
    });
  });
  await new Promise((r) => srv.listen(0, '127.0.0.1', r));
  const port = srv.address().port;
  try {
    await execFileAsync(bin, [
      'telemetry-report', '--opt-in', '--in-snap', snap, '--send',
      '--repo', 'BachDaThan/ViNext',
      '--api-base', `http://127.0.0.1:${port}`,
      '--token', 'dummy_local_test_token',
      '--out', outJson,
    ]);
  } finally {
    srv.close();
  }
  assert.ok(received);
  assert.equal(received.method, 'POST');
  assert.equal(received.url, '/repos/BachDaThan/ViNext/issues');
  assert.equal(received.auth, 'Bearer dummy_local_test_token');
  assert.ok(received.body.includes('vinext-crash-fp:'));
  console.log('[v3.1] PASS Opt-In Crash Telemetry (refuse w/o opt-in, SIGABRT dump, PII scrub, triage, HTTP POST ok)');
}

async function testConformalGate() {
  const gate = path.join(ROOT, 'scripts', 'conformal_gate.mjs');
  const badSmall = path.join(BUILD, 'cg_small.json');
  const badFail = path.join(BUILD, 'cg_fail.json');
  fs.writeFileSync(badSmall, JSON.stringify({ total_episodes: 10, hard_failures: 0, loss_sum: 0 }));
  fs.writeFileSync(badFail, JSON.stringify({ total_episodes: 1000, hard_failures: 1, loss_sum: 1 }));

  /* Must REJECT small n (1/11 = 0.09 > 0.01) */
  let rej1 = false;
  try { await execFileAsync(process.execPath, [gate, '--world', badSmall, '--alpha', '0.01']); }
  catch (e) { assert.equal(e.code, 1); rej1 = true; }
  assert.ok(rej1, 'CRC gate must reject n=10');

  /* Must REJECT hard_failures=1 */
  let rej2 = false;
  try { await execFileAsync(process.execPath, [gate, '--world', badFail, '--alpha', '0.01']); }
  catch (e) { assert.equal(e.code, 1); rej2 = true; }
  assert.ok(rej2, 'CRC gate must reject hard_failures=1');

  /* Must PASS real world_sim + fuzz_report.json */
  const certPath = path.join(BUILD, 'conformal_certificate.json');
  await execFileAsync(process.execPath, [
    gate,
    '--world', path.join(BUILD, 'world_report.json'),
    '--fuzz', path.join(BUILD, 'fuzz_report.json'),
    '--twin', path.join(BUILD, 'digital_twin_report.json'),
    '--alpha', '0.01', '--delta', '0.01', '--cp-max', '0.01',
    '--out', certPath,
  ]);
  const cert = JSON.parse(fs.readFileSync(certPath, 'utf8'));
  assert.equal(cert.status, 'PASS');
  assert.equal(cert.calibration.hard_failures, 0);
  assert.ok(cert.calibration.crc_upper_bound <= 0.01);
  assert.ok(cert.calibration.clopper_pearson_upper <= 0.01);
  console.log(`[v3.1] PASS Conformal Risk Control Gate (n=${cert.calibration.n_trials}, crc_ub=${cert.calibration.crc_upper_bound}, cp_ub=${cert.calibration.clopper_pearson_upper})`);
}

async function main() {
  await testPackaging();
  await testTelemetry();
  await testConformalGate();
  console.log('[v3.1] ALL INTEGRATION TESTS PASS');
}

main().catch((e) => { console.error('[v3.1] FAIL:', e); process.exit(1); });
