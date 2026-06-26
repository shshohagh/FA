<?php
/**
 * Bank Reference Patterns - Pre-install readiness check
 *
 * Safe for clients:
 * - read-only checks only
 * - no database writes
 * - no file modifications
 */

declare(strict_types=1);

header('Content-Type: text/plain; charset=UTF-8');

function out(string $line = ''): void
{
	echo $line . PHP_EOL;
}

function pass(string $msg): void
{
	out("[PASS] " . $msg);
}

function fail(string $msg): void
{
	out("[FAIL] " . $msg);
}

function warn(string $msg): void
{
	out("[WARN] " . $msg);
}

function normalize(string $path): string
{
	return str_replace('\\', '/', $path);
}

/** Locate FA root by marker file (works on any host, OS, or URL). */
function locate_fa_root(string $startDir): ?string
{
	$dir = normalize(realpath($startDir) ?: $startDir);
	for ($n = 0; $n < 10; $n++) {
		if (is_file($dir . '/includes/session.inc'))
			return $dir;
		$parent = dirname($dir);
		if ($parent === $dir)
			break;
		$dir = normalize($parent);
	}
	return null;
}

function read_config_kv(string $configPath): array
{
	$data = [];
	$lines = @file($configPath, FILE_IGNORE_NEW_LINES);
	if ($lines === false) {
		return $data;
	}

	foreach ($lines as $line) {
		$line = trim($line);
		if ($line === '') {
			continue;
		}
		$parts = explode(':', $line, 2);
		if (count($parts) !== 2) {
			continue;
		}
		$key = trim($parts[0]);
		$val = trim($parts[1]);
		if ($key !== '') {
			$data[$key] = $val;
		}
	}
	return $data;
}

out("Bank Reference Patterns - Pre-install Check");
out("============================================");
out("Time: " . date('Y-m-d H:i:s'));
out();

$scriptDir = __DIR__;
$moduleName = basename($scriptDir);
$rootDir = locate_fa_root($scriptDir);
$actualModulePath = normalize(realpath($scriptDir) ?: $scriptDir);
$relModulePath = $rootDir !== null
	? ltrim(substr($actualModulePath, strlen(normalize($rootDir))), '/')
	: '';
$allowedRelPaths = array('modules/bank_ref_patterns', 'extensions/bank_ref_patterns');

$errors = 0;
$warnings = 0;

out("Detected paths");
out("--------------");
out("FA root     : " . ($rootDir !== null ? $rootDir : '(not found)'));
out("Module path : " . $actualModulePath);
out("Relative    : " . ($relModulePath !== '' ? $relModulePath : '(unknown)'));
out();

out("Checks");
out("------");

if ($moduleName === 'bank_ref_patterns') {
	pass("Module folder name is 'bank_ref_patterns'.");
} else {
	fail("Module folder name is '{$moduleName}', expected 'bank_ref_patterns'.");
	$errors++;
}

if ($rootDir === null) {
	fail("Cannot locate FrontAccounting root (missing includes/session.inc above this folder).");
	$errors++;
} elseif (in_array($relModulePath, $allowedRelPaths, true)) {
	pass("Module is under FA at {$relModulePath}.");
} else {
	fail("Module must be at modules/bank_ref_patterns or extensions/bank_ref_patterns under FA root.");
	out("       Found relative path: " . ($relModulePath !== '' ? $relModulePath : '(empty)'));
	$errors++;
}

$requiredFiles = [
	'_init/config',
	'hooks.php',
	'bank_ref_patterns.inc',
	'bank_ref_patterns_setup.php',
	'sql/bank_ref_patterns.sql',
	'index.php',
];

foreach ($requiredFiles as $relative) {
	$path = $scriptDir . DIRECTORY_SEPARATOR . str_replace('/', DIRECTORY_SEPARATOR, $relative);
	if (is_file($path)) {
		pass("Required file exists: {$relative}");
	} else {
		fail("Missing required file: {$relative}");
		$errors++;
	}
}

$configPath = $scriptDir . DIRECTORY_SEPARATOR . '_init' . DIRECTORY_SEPARATOR . 'config';
if (!is_file($configPath)) {
	fail("Cannot validate _init/config because it is missing.");
	$errors++;
} else {
	$raw = @file($configPath, FILE_IGNORE_NEW_LINES);
	if ($raw === false) {
		fail("Cannot read _init/config.");
		$errors++;
	} else {
		$hasEquals = false;
		$invalidLine = null;
		foreach ($raw as $line) {
			$t = trim($line);
			if ($t === '') {
				continue;
			}
			if (strpos($t, '#') === 0) {
				$invalidLine = $line;
				break;
			}
			if (strpos($t, '=') !== false && strpos($t, ':') === false) {
				$hasEquals = true;
			}
			if (strpos($t, ':') === false) {
				$invalidLine = $line;
				break;
			}
		}

		if ($invalidLine !== null) {
			fail("_init/config has non-FA control-file format line: {$invalidLine}");
			$errors++;
		} else {
			pass("_init/config lines look parseable by FrontAccounting (Key: Value).");
		}

		if ($hasEquals) {
			fail("_init/config appears to use '=' style. Use ':' style only.");
			$errors++;
		}

		$cfg = read_config_kv($configPath);
		$requiredKeys = ['Name', 'Version', 'Type', 'Package', 'InstallPath'];
		foreach ($requiredKeys as $key) {
			if (isset($cfg[$key]) && $cfg[$key] !== '') {
				pass("_init/config key present: {$key}");
			} else {
				fail("_init/config missing key: {$key}");
				$errors++;
			}
		}

		if (($cfg['Type'] ?? '') !== '' && strtolower($cfg['Type']) !== 'extension') {
			warn("Type is '{$cfg['Type']}', expected 'extension'.");
			$warnings++;
		}

		if (($cfg['Package'] ?? '') !== '' && $cfg['Package'] !== 'bank_ref_patterns') {
			warn("Package is '{$cfg['Package']}', expected 'bank_ref_patterns'.");
			$warnings++;
		}

		if (($cfg['InstallPath'] ?? '') !== '' && $relModulePath !== ''
			&& normalize($cfg['InstallPath']) !== $relModulePath) {
			warn("InstallPath is '{$cfg['InstallPath']}' but folder is at '{$relModulePath}'.");
			$warnings++;
		} elseif (($cfg['InstallPath'] ?? '') !== ''
			&& !in_array(normalize($cfg['InstallPath']), $allowedRelPaths, true)) {
			warn("InstallPath is '{$cfg['InstallPath']}', expected modules/... or extensions/... under FA root.");
			$warnings++;
		}
	}
}

if ($rootDir !== null) {
	$modulesDir = $rootDir . DIRECTORY_SEPARATOR . 'modules';
	if (is_dir($modulesDir) && is_readable($modulesDir)) {
		pass("FA modules directory is readable.");
	} elseif ($relModulePath === 'extensions/bank_ref_patterns') {
		pass("Using extensions/ path (modules/ not required for this layout).");
	} else {
		fail("FA modules directory is missing or not readable by PHP.");
		$errors++;
	}
}

out();
out("Summary");
out("-------");
out("Errors   : {$errors}");
out("Warnings : {$warnings}");

if ($errors === 0) {
	out();
	pass("Pre-install readiness check passed.");
	out("You can proceed to Setup -> Install/Activate extensions.");
	exit(0);
}

out();
fail("Pre-install readiness check failed.");
out("Fix the failed items first, then rerun this script.");
exit(1);

