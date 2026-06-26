<?php
/**********************************************************************
 * Bank payment/deposit reference patterns — helper functions (extension).
 ***********************************************************************/

/** Normalize path separators for comparisons (Windows/Linux/VPS/cPanel). */
function bank_ref_patterns_norm_path($path)
{
	return str_replace('\\', '/', $path);
}

/**
 * FrontAccounting web root (directory containing includes/session.inc).
 * Uses global $path_to_root when set, otherwise walks up from this file.
 */
function bank_ref_patterns_fa_root()
{
	static $root;

	if ($root !== null)
		return $root;

	global $path_to_root;
	if (!empty($path_to_root)) {
		$try = bank_ref_patterns_norm_path($path_to_root);
		if (is_file($try . '/includes/session.inc'))
			return $root = rtrim($try, '/');
	}

	$dir = bank_ref_patterns_norm_path(realpath(__DIR__) ?: __DIR__);
	for ($n = 0; $n < 10; $n++) {
		if (is_file($dir . '/includes/session.inc'))
			return $root = $dir;
		$parent = dirname($dir);
		if ($parent === $dir)
			break;
		$dir = $parent;
	}
	return $root = bank_ref_patterns_norm_path(dirname(dirname(__DIR__)));
}

/** Path from FA root to this extension directory (e.g. modules/bank_ref_patterns). */
function bank_ref_patterns_rel_path()
{
	static $rel;

	if ($rel !== null)
		return $rel;

	$root = bank_ref_patterns_fa_root();
	$here = bank_ref_patterns_norm_path(realpath(__DIR__) ?: __DIR__);
	$prefix = $root . '/';
	if (strpos($here, $prefix) === 0)
		return $rel = substr($here, strlen($prefix));

	return $rel = '';
}

/** $path_to_root for entry scripts in this package (FA convention: ../.. per level). */
function bank_ref_patterns_path_to_root_for_script()
{
	$rel = bank_ref_patterns_rel_path();
	if ($rel === '')
		return '../..';
	$depth = substr_count($rel, '/') + 1;
	return implode('/', array_fill(0, $depth, '..'));
}

/** Menu / link target for bank_ref_patterns_setup.php (no fixed host or port). */
function bank_ref_patterns_setup_menu_url()
{
	global $path_to_root;
	$root = !empty($path_to_root) ? bank_ref_patterns_norm_path($path_to_root) : bank_ref_patterns_fa_root();
	$rel = bank_ref_patterns_rel_path();
	return rtrim($root, '/') . '/' . $rel . '/bank_ref_patterns_setup.php?';
}

/**
 * Load config row id=1 or defaults.
 */
function bank_ref_patterns_get_config()
{
	global $bank_ref_patterns_cfg_cache;
	if (isset($bank_ref_patterns_cfg_cache))
		return $bank_ref_patterns_cfg_cache;

	$sql = "SELECT * FROM " . TB_PREF . "bank_ref_pattern_config WHERE id=1";
	$res = @db_query($sql, "bank ref config");
	$row = $res ? db_fetch($res) : null;
	if (!$row)
	{
		$bank_ref_patterns_cfg_cache = array(
			'sequence_mode' => 'A',
			'payment_pattern' => '{YYYY}{MM}{003}{CUR}',
			'deposit_pattern' => '{YYYY}{MM}{003}{CUR}',
			'enabled' => 0,
		);
		return $bank_ref_patterns_cfg_cache;
	}
	$bank_ref_patterns_cfg_cache = $row;
	return $bank_ref_patterns_cfg_cache;
}

function bank_ref_patterns_clear_config_cache()
{
	global $bank_ref_patterns_cfg_cache;
	unset($bank_ref_patterns_cfg_cache);
}

/** True if extension tables exist (activated / schema installed). */
function bank_ref_patterns_tables_ready()
{
	$db = @db_query("SHOW TABLES LIKE '" . TB_PREF . "bank_ref_pattern_config'");
	return $db && db_num_rows($db) > 0;
}

function bank_ref_patterns_enabled()
{
	if (!bank_ref_patterns_tables_ready())
		return false;
	$cfg = bank_ref_patterns_get_config();
	if (!$cfg)
		return false;
	return isset($cfg['enabled']) && (int)$cfg['enabled'] === 1;
}

/** Transaction types handled by this extension. */
function bank_ref_patterns_supported_types()
{
	return array(ST_BANKPAYMENT, ST_BANKDEPOSIT, ST_CUSTPAYMENT, ST_SUPPAYMENT);
}

/** payment_pattern for outflows; deposit_pattern for inflows. */
function bank_ref_patterns_pattern_for_type($trans_type, $cfg)
{
	if (in_array($trans_type, array(ST_BANKPAYMENT, ST_SUPPAYMENT)))
		return @$cfg['payment_pattern'];
	if (in_array($trans_type, array(ST_BANKDEPOSIT, ST_CUSTPAYMENT)))
		return @$cfg['deposit_pattern'];
	return null;
}

/** Add missing config columns on companies installed before v1.0.3 schema. */
function bank_ref_patterns_ensure_schema()
{
	if (!bank_ref_patterns_tables_ready())
		return false;

	$cols = array(
		'refl_custpay_id' => "ADD COLUMN `refl_custpay_id` int(11) NOT NULL DEFAULT 0",
		'refl_suppay_id' => "ADD COLUMN `refl_suppay_id` int(11) NOT NULL DEFAULT 0",
		'saved_custpay_pattern' => "ADD COLUMN `saved_custpay_pattern` varchar(35) NOT NULL DEFAULT ''",
		'saved_suppay_pattern' => "ADD COLUMN `saved_suppay_pattern` varchar(35) NOT NULL DEFAULT ''",
	);
	$added = false;
	foreach ($cols as $col => $alter) {
		$res = @db_query("SHOW COLUMNS FROM " . TB_PREF . "bank_ref_pattern_config LIKE " . db_escape($col));
		if ($res && db_num_rows($res) > 0)
			continue;
		@db_query("ALTER TABLE " . TB_PREF . "bank_ref_pattern_config " . $alter, "bank ref schema");
		$added = true;
	}
	if ($added) {
		bank_ref_patterns_clear_config_cache();
		$cfg = bank_ref_patterns_get_config();
		if (isset($cfg['enabled']) && (int)$cfg['enabled'] === 1)
			bank_ref_patterns_patch_reflines_install();
	}
	return true;
}

/**
 * Replace date / user / currency tokens (not numeric sequence token).
 */
function bank_ref_patterns_expand_tokens($template, $date_sql, $curr_code, $user_id)
{
	$date_ui = sql2date($date_sql);
	list($d, $m, $y) = explode_date_to_dmy($date_ui);
	$y = (int)$y;
	$m = (int)$m;

	$r = str_replace(
		array('{YYYY}', '{YY}', '{MM}', '{CUR}', '{UU}'),
		array(
			sprintf('%04d', $y),
			sprintf('%02d', $y % 100),
			sprintf('%02d', $m),
			substr(preg_replace('/[^A-Za-z]/', '', $curr_code), 0, 3) ?: 'XXX',
			sprintf('%02d', (int)$user_id),
		),
		$template
	);
	return $r;
}

/**
 * Extract first numeric placeholder like {001}; returns [width] or null.
 */
function bank_ref_patterns_parse_seq_slot($s, &$width)
{
	$width = 0;
	if (!preg_match('/\{([0-9]+)\}/', $s, $m))
		return false;
	$width = strlen($m[1]);
	return true;
}

/**
 * Insert formatted sequence number into template (after other tokens expanded).
 */
function bank_ref_patterns_apply_seq($template, $seq, $width)
{
	return preg_replace('/\{[0-9]+\}/', sprintf('%0' . (int)$width . 'd', (int)$seq), $template, 1);
}

function bank_ref_patterns_period_key($date_sql)
{
	$d = sql2date($date_sql);
	list($day, $month, $year) = explode_date_to_dmy($d);
	return sprintf('%04d%02d', (int)$year, (int)$month);
}

function bank_ref_patterns_curr_key($mode, $curr_code)
{
	$mode = strtoupper($mode);
	if ($mode === 'B')
		return '';
	return strtoupper(substr(preg_replace('/[^A-Z]/i', '', $curr_code), 0, 3));
}

function bank_ref_patterns_peek_seq($trans_type, $yyyymm, $curr_key)
{
	$sql = "SELECT last_seq FROM " . TB_PREF . "bank_ref_sequence WHERE trans_type=" . db_escape($trans_type)
		. " AND yyyymm=" . db_escape($yyyymm) . " AND curr_code=" . db_escape($curr_key);
	$res = db_query($sql, "peek bank ref seq");
	$row = db_fetch($res);
	$last = $row ? (int)$row['last_seq'] : 0;
	return $last + 1;
}

/**
 * Atomically increment and return new sequence value for period/currency key.
 */
function bank_ref_patterns_next_seq($trans_type, $yyyymm, $curr_key)
{
	begin_transaction();

	$sql = "SELECT last_seq FROM " . TB_PREF . "bank_ref_sequence WHERE trans_type=" . db_escape($trans_type)
		. " AND yyyymm=" . db_escape($yyyymm) . " AND curr_code=" . db_escape($curr_key)
		. " FOR UPDATE";
	$res = db_query($sql, "lock bank ref seq");
	$row = db_fetch($res);
	if ($row)
	{
		$next = (int)$row['last_seq'] + 1;
		$sql = "UPDATE " . TB_PREF . "bank_ref_sequence SET last_seq=" . db_escape($next)
			. " WHERE trans_type=" . db_escape($trans_type) . " AND yyyymm=" . db_escape($yyyymm)
			. " AND curr_code=" . db_escape($curr_key);
		db_query($sql, "update bank ref seq");
	} else {
		$next = 1;
		$sql = "INSERT INTO " . TB_PREF . "bank_ref_sequence (trans_type, yyyymm, curr_code, last_seq) VALUES ("
			. db_escape($trans_type) . "," . db_escape($yyyymm) . "," . db_escape($curr_key) . "," . db_escape($next) . ")";
		db_query($sql, "insert bank ref seq");
	}

	commit_transaction();
	return $next;
}

/**
 * Build reference string; $allocate true consumes next number from sequence.
 */
function bank_ref_patterns_build($trans_type, $bank_account_id, $date_sql, $allocate)
{
	global $path_to_root;

	if (!in_array($trans_type, bank_ref_patterns_supported_types()))
		return null;

	if ($bank_account_id === null || $bank_account_id === '' || !$date_sql)
		return null;

	if (!function_exists('get_bank_account_currency'))
		include_once($path_to_root . "/includes/banking.inc");

	$cfg = bank_ref_patterns_get_config();
	$pattern = bank_ref_patterns_pattern_for_type($trans_type, $cfg);
	if ($pattern === null || $pattern === '')
		return null;

	$curr = get_bank_account_currency($bank_account_id);
	$user = @$_SESSION['wa_current_user']->user;
	$t = bank_ref_patterns_expand_tokens($pattern, $date_sql, $curr, $user);

	$width = 3;
	if (!bank_ref_patterns_parse_seq_slot($t, $width))
		return null;

	$mode = @$cfg['sequence_mode'] ?: 'A';
	$yyyymm = bank_ref_patterns_period_key($date_sql);
	$ckey = bank_ref_patterns_curr_key($mode, $curr);

	$seq = $allocate
		? bank_ref_patterns_next_seq($trans_type, $yyyymm, $ckey)
		: bank_ref_patterns_peek_seq($trans_type, $yyyymm, $ckey);

	return bank_ref_patterns_apply_seq($t, $seq, $width);
}

/**
 * Set $_POST['ref'] on AR/AP/bank entry screens when addon is active.
 * Returns false when posting with AUTO and generation failed.
 */
function bank_ref_patterns_try_set_form_ref($trans_type, $bank_account, $date, $allocate, $is_new)
{
	if (!$is_new || !bank_ref_patterns_enabled())
		return true;

	if ($bank_account === null || $bank_account === '' || !$date || !is_date($date))
		return true;

	$ref = bank_ref_patterns_build($trans_type, $bank_account, date2sql($date), $allocate);
	if ($ref !== null && $ref !== '') {
		$_POST['ref'] = $ref;
		return true;
	}
	if ($allocate && strtoupper(trim((string)get_post('ref'))) === 'AUTO') {
		display_error(_('Addon is active but failed to generate bank reference. Transaction was not posted to avoid saving AUTO. Please verify date, bank account currency, and pattern tokens.'), true);
		return false;
	}
	return true;
}

/** Preview reference for form display; falls back when addon off or build fails. */
function bank_ref_patterns_form_ref($trans_type, $bank_account, $date, $fallback_ref)
{
	if (!bank_ref_patterns_enabled())
		return $fallback_ref;
	if ($bank_account === null || $bank_account === '' || !$date || !is_date($date))
		return $fallback_ref;
	$ref = bank_ref_patterns_build($trans_type, $bank_account, date2sql($date), false);
	return ($ref !== null && $ref !== '') ? $ref : $fallback_ref;
}

/**
 * Runs for every user on gl_bank.php — no extra role check; only FA’s usual payment/deposit
 * rights apply.
 */
function bank_ref_patterns_try_pre_header()
{
	bank_ref_patterns_ensure_company_provisioned();

	if (!function_exists('basename') || basename(@$_SERVER['PHP_SELF']) != 'gl_bank.php')
		return;

	if (!isset($_SESSION['pay_items']))
		return;

	if (!bank_ref_patterns_enabled())
		return;

	$order = $_SESSION['pay_items'];
	if ($order->order_id != 0)
		return;

	$bank = get_post('bank_account', null);
	$date_ = get_post('date_');
	if (($bank === null || $bank === '') || !$date_ || !is_date($date_))
		return;

	$allocate = isset($_POST['Process']) && $_POST['Process'] !== '';
	$date_sql = date2sql($date_);
	$ref = bank_ref_patterns_build($order->trans_type, $bank, $date_sql, $allocate);
	if ($ref != null && $ref != '')
	{
		$_POST['ref'] = $ref;
		$order->reference = $ref;
	}
	elseif ($allocate && strtoupper(trim((string)get_post('ref'))) === 'AUTO')
	{
		display_error(_('Addon is active but failed to generate bank reference. Transaction was not posted to avoid saving AUTO. Please verify date, bank account currency, and pattern tokens.'), true);
		unset($_POST['Process']);
	}
}

/**
 * Final safety net before DB write.
 * If ACTIVE and reference is blank/AUTO on new bank payment/deposit, generate one.
 */
function bank_ref_patterns_try_db_prewrite(&$args, $trans_type)
{
	if (!in_array($trans_type, bank_ref_patterns_supported_types()))
		return;
	if (!bank_ref_patterns_enabled())
		return;

	// Keep existing references on edits.
	if (!empty($args->trans_no))
		return;

	$ref = trim((string)$args->ref);
	if ($ref !== '' && strtoupper($ref) !== 'AUTO')
		return;

	$bank = null;
	if (isset($args->from_account) && $args->from_account !== '')
		$bank = $args->from_account;
	elseif (isset($args->bank_account) && $args->bank_account !== '')
		$bank = $args->bank_account;

	if ($bank === null || $bank === '' || empty($args->date_))
		return;

	$date_sql = date2sql($args->date_);
	$new_ref = bank_ref_patterns_build($trans_type, $bank, $date_sql, true);
	if ($new_ref !== null && $new_ref !== '')
		$args->ref = $new_ref;
}

/** Legacy refline pattern so any non-empty reference passes validation. */
define('BANK_REF_LEGACY_PATTERN', 'AUTO');

function bank_ref_patterns_patch_one_refline($trans_type, $cfg_id_field, $cfg_pattern_field)
{
	$sql = "SELECT id, pattern FROM " . TB_PREF . "reflines WHERE trans_type=" . db_escape($trans_type)
		. " AND `default`=1 AND inactive=0 ORDER BY id ASC LIMIT 1";
	$res = db_query($sql, "refline type " . $trans_type);
	if (!$row = db_fetch($res))
		return;

	$upd = "UPDATE " . TB_PREF . "bank_ref_pattern_config SET " . $cfg_id_field . "=" . db_escape($row['id']);
	if ($row['pattern'] != BANK_REF_LEGACY_PATTERN)
		$upd .= ", " . $cfg_pattern_field . "=" . db_escape($row['pattern']);
	$upd .= " WHERE id=1";
	db_query($upd, "cfg refline " . $trans_type);
	db_query("UPDATE " . TB_PREF . "reflines SET pattern=" . db_escape(BANK_REF_LEGACY_PATTERN)
		. ", description=" . db_escape(_("Automatic (bank ref patterns extension)"))
		. " WHERE id=" . db_escape($row['id']), "patch refline " . $trans_type);
}

function bank_ref_patterns_restore_one_refline($cfg, $cfg_id_field, $cfg_pattern_field)
{
	if (empty($cfg[$cfg_id_field]) || @$cfg[$cfg_pattern_field] === '')
		return;
	db_query("UPDATE " . TB_PREF . "reflines SET pattern=" . db_escape($cfg[$cfg_pattern_field])
		. ", description='' WHERE id=" . db_escape($cfg[$cfg_id_field]), "restore refline");
}

/**
 * Point default payment/deposit reflines to a legacy pattern and backup originals.
 */
function bank_ref_patterns_patch_reflines_install()
{
	bank_ref_patterns_ensure_schema();
	bank_ref_patterns_patch_one_refline(ST_BANKPAYMENT, 'refl_pay_id', 'saved_pay_pattern');
	bank_ref_patterns_patch_one_refline(ST_BANKDEPOSIT, 'refl_dep_id', 'saved_dep_pattern');
	bank_ref_patterns_patch_one_refline(ST_CUSTPAYMENT, 'refl_custpay_id', 'saved_custpay_pattern');
	bank_ref_patterns_patch_one_refline(ST_SUPPAYMENT, 'refl_suppay_id', 'saved_suppay_pattern');
}

function bank_ref_patterns_patch_reflines_remove()
{
	$cfg = bank_ref_patterns_get_config();
	bank_ref_patterns_restore_one_refline($cfg, 'refl_pay_id', 'saved_pay_pattern');
	bank_ref_patterns_restore_one_refline($cfg, 'refl_dep_id', 'saved_dep_pattern');
	bank_ref_patterns_restore_one_refline($cfg, 'refl_custpay_id', 'saved_custpay_pattern');
	bank_ref_patterns_restore_one_refline($cfg, 'refl_suppay_id', 'saved_suppay_pattern');
}

/**
 * Keep core reflines aligned with extension enabled flag:
 * - enabled=1 -> patch default bank reflines to AUTO
 * - enabled=0 -> restore saved standard patterns
 */
function bank_ref_patterns_apply_enabled_state()
{
	$cfg = bank_ref_patterns_get_config();
	if (isset($cfg['enabled']) && (int)$cfg['enabled'] === 1)
		bank_ref_patterns_patch_reflines_install();
	else
		bank_ref_patterns_patch_reflines_remove();
}

function bank_ref_patterns_replace_once($src, $old, $new)
{
	$pos = strpos($src, $old);
	if ($pos === false)
		return false;
	return substr($src, 0, $pos) . $new . substr($src, $pos + strlen($old));
}

function bank_ref_patterns_patch_file($path, $operations, $check_only=false)
{
	if (!file_exists($path) || !is_readable($path))
		return false;
	$src = file_get_contents($path);
	if ($src === false)
		return false;

	foreach ($operations as $op) {
		if (strpos($src, $op['check']) !== false)
			continue;
		if ($check_only)
			return false;
		$patched = bank_ref_patterns_replace_once($src, $op['old'], $op['new']);
		if ($patched === false)
			return false;
		$src = $patched;
	}

	if ($check_only)
		return true;

	if (!is_writable($path))
		return false;

	$backup_dir = __DIR__ . '/_patch_backup';
	if (!is_dir($backup_dir))
		@mkdir($backup_dir, 0777, true);
	$backup_file = $backup_dir . '/' . basename($path) . '.bak';
	if (!file_exists($backup_file))
		@file_put_contents($backup_file, file_get_contents($path));

	return file_put_contents($path, $src) !== false;
}

function bank_ref_patterns_apply_core_patches($check_only=false)
{
	global $path_to_root;

	$refs = $path_to_root . '/includes/references.inc';
	$bank_ui = $path_to_root . '/gl/includes/ui/gl_bank_ui.inc';
	$forms_setup = $path_to_root . '/admin/forms_setup.php';
	$reflines_db = $path_to_root . '/includes/db/class.reflines_db.inc';

	$ok = true;

	$ok = $ok && bank_ref_patterns_patch_file($refs, array(
		array(
			'check' => "ST_BANKPAYMENT => array('date', 'user', 'currency'),",
			'old'   => "ST_BANKPAYMENT => array('date', 'user'),",
			'new'   => "ST_BANKPAYMENT => array('date', 'user', 'currency'),",
		),
		array(
			'check' => "ST_BANKDEPOSIT => array('date', 'user', 'currency'),",
			'old'   => "ST_BANKDEPOSIT => array('date', 'user'),",
			'new'   => "ST_BANKDEPOSIT => array('date', 'user', 'currency'),",
		),
		array(
			'check' => "\t'CUR' => 'currency',",
			'old'   => "\t'UU' => 'user',\n \t'P' => 'pos',",
			'new'   => "\t'UU' => 'user',\n\t'CUR' => 'currency',\n \t'P' => 'pos',",
		),
		array(
			'check' => "function _resolve_bank_currency(\$type, \$context)",
			'old'   => "	function _legacy_line(\$refline)\n\t{\n\t\treturn strpbrk(\$refline['pattern'], '{}') == false;\n\t}\n",
			'new'   => "	function _legacy_line(\$refline)\n\t{\n\t\treturn strpbrk(\$refline['pattern'], '{}') == false;\n\t}\n\n\tfunction _resolve_bank_currency(\$type, \$context)\n\t{\n\t\tglobal \$path_to_root;\n\t\tif (!in_array(\$type, array(ST_BANKPAYMENT, ST_BANKDEPOSIT)))\n\t\t\treturn null;\n\t\tif (is_array(\$context) && isset(\$context['currency']) && \$context['currency'] !== '')\n\t\t\treturn strtoupper(\$context['currency']);\n\t\t\$bank_id = null;\n\t\tif (is_array(\$context) && isset(\$context['bank_account']) && \$context['bank_account'] !== '')\n\t\t\t\$bank_id = \$context['bank_account'];\n\t\telseif (isset(\$_POST['bank_account']) && \$_POST['bank_account'] !== '')\n\t\t\t\$bank_id = \$_POST['bank_account'];\n\t\tif (\$bank_id === null || \$bank_id === '')\n\t\t\treturn strtoupper(get_company_currency());\n\t\tif (!function_exists('get_bank_account_currency'))\n\t\t\tinclude_once(\$path_to_root . \"/includes/banking.inc\");\n\t\t\$curr = get_bank_account_currency(\$bank_id);\n\t\treturn \$curr ? strtoupper(\$curr) : strtoupper(get_company_currency());\n\t}\n",
		),
		array(
			'check' => "\t\tif (!isset(\$context['currency']) || \$context['currency'] === '')",
			'old'   => "\t\t\$context['user'] = \$_SESSION['wa_current_user']->user;\n\t\t\$context['pos'] = \$_SESSION['wa_current_user']->pos;\n\t\t\$out = '';\n",
			'new'   => "\t\t\$context['user'] = \$_SESSION['wa_current_user']->user;\n\t\t\$context['pos'] = \$_SESSION['wa_current_user']->pos;\n\t\tif (!isset(\$context['currency']) || \$context['currency'] === '')\n\t\t{\n\t\t\t\$curr = \$this->_resolve_bank_currency(\$type, \$context);\n\t\t\tif (\$curr !== null)\n\t\t\t\t\$context['currency'] = \$curr;\n\t\t}\n\t\t\$out = '';\n",
		),
		array(
			'check' => "\t\t\t\t\t\tcase 'CUR':",
			'old'   => "\t\t\t\t\t\tcase 'UU':\n\t\t\t\t\t\t\t\$out .= sprintf('%02d', \$context['user']);\n\t\t\t\t\t\tbreak;\n",
			'new'   => "\t\t\t\t\t\tcase 'UU':\n\t\t\t\t\t\t\t\$out .= sprintf('%02d', \$context['user']);\n\t\t\t\t\t\tbreak;\n\t\t\t\t\t\tcase 'CUR':\n\t\t\t\t\t\t\t\$out .= sprintf('%s', strtoupper(\$context['currency']));\n\t\t\t\t\t\tbreak;\n",
		),
		array(
			'check' => "\t\t\$currency = @\$context['currency'] ? strtoupper(\$context['currency']) : '[A-Z]{3,}';",
			'old'   => "\t\t\$cust = @\$context['customer'] ? \$context['customer'] : '\\d+';\n\t\t\$supp = @\$context['supplier'] ? \$context['supplier'] : '\\d+';\n\t\t\$branch = @\$context['branch'] ? \$context['branch'] : '\\d+';\n\t\t\$location = @\$context['location'] ? \$context['location'] : '[a-z0-9]+';\n \t\t\$pos = @\$context['pos'] ? \$context['pos'] : '\\d+';\n\t\t\$user = sprintf(\"%02d\", \$_SESSION['wa_current_user']->user);\n",
			'new'   => "\t\t\$cust = @\$context['customer'] ? \$context['customer'] : '\\d+';\n\t\t\$supp = @\$context['supplier'] ? \$context['supplier'] : '\\d+';\n\t\t\$branch = @\$context['branch'] ? \$context['branch'] : '\\d+';\n\t\t\$location = @\$context['location'] ? \$context['location'] : '[a-z0-9]+';\n\t\t\$currency = @\$context['currency'] ? strtoupper(\$context['currency']) : '[A-Z]{3,}';\n \t\t\$pos = @\$context['pos'] ? \$context['pos'] : '\\d+';\n\t\t\$user = sprintf(\"%02d\", \$_SESSION['wa_current_user']->user);\n",
		),
		array(
			'check' => "\t\t\t\t'/\\{CUR\\}/',",
			'old'   => "\t\t\t\t'/\\{L\\}/',\n\t\t\t\t'/\\{UU\\}/',\n \t\t\t\t'/\\{P\\}/',",
			'new'   => "\t\t\t\t'/\\{L\\}/',\n\t\t\t\t'/\\{UU\\}/',\n\t\t\t\t'/\\{CUR\\}/',\n \t\t\t\t'/\\{P\\}/',",
		),
		array(
			'check' => "\t\t\t\t\$currency,",
			'old'   => "\t\t\t\t\$location,\n\t\t\t\t\$user,\n \t\t\t\t\$pos,",
			'new'   => "\t\t\t\t\$location,\n\t\t\t\t\$user,\n\t\t\t\t\$currency,\n \t\t\t\t\$pos,",
		),
		array(
			'check' => "\t\t\tif (!is_numeric(\$ph))\n\t\t\t\t\$ph = strtoupper(\$ph);",
			'old'   => "\t\t\t\$ph = substr(\$template, \$start+1, \$stop-\$start-1);\n\t\t\t\$template = substr(\$template, \$stop+1);",
			'new'   => "\t\t\t\$ph = substr(\$template, \$start+1, \$stop-\$start-1);\n\t\t\tif (!is_numeric(\$ph))\n\t\t\t\t\$ph = strtoupper(\$ph);\n\t\t\t\$template = substr(\$template, \$stop+1);",
		),
	), $check_only);

	$cust_pay = $path_to_root . '/sales/customer_payments.php';
	$supp_pay = $path_to_root . '/purchasing/supplier_payment.php';

	$ok = $ok && bank_ref_patterns_patch_file($refs, array(
		array(
			'check' => "ST_SUPPAYMENT => array('date', 'user', 'currency'),",
			'old'   => "ST_SUPPAYMENT => array('date', 'user'),",
			'new'   => "ST_SUPPAYMENT => array('date', 'user', 'currency'),",
		),
		array(
			'check' => "ST_CUSTPAYMENT => array('date', 'user', 'currency'),",
			'old'   => "ST_CUSTPAYMENT => array('date', 'user'),",
			'new'   => "ST_CUSTPAYMENT => array('date', 'user', 'currency'),",
		),
		array(
			'check' => "ST_CUSTPAYMENT, ST_SUPPAYMENT",
			'old'   => "if (!in_array(\$type, array(ST_BANKPAYMENT, ST_BANKDEPOSIT)))",
			'new'   => "if (!in_array(\$type, array(ST_BANKPAYMENT, ST_BANKDEPOSIT, ST_CUSTPAYMENT, ST_SUPPAYMENT)))",
		),
	), $check_only);

	$ok = $ok && bank_ref_patterns_patch_file($cust_pay, array(
		array(
			'check' => "bank_ref_patterns_try_set_form_ref(ST_CUSTPAYMENT",
			'old'   => "\tif (!\$_SESSION['alloc']->trans_no && !isset(\$_POST['charge'])) \n\t\t\$_POST['ref'] = \$Refs->get_next(ST_CUSTPAYMENT, null, array(\n\t\t\t'customer' => get_post('customer_id'), 'date' => get_post('DateBanked')));",
			'new'   => "\tif (!\$_SESSION['alloc']->trans_no && !isset(\$_POST['charge'])) {\n\t\tif (function_exists('bank_ref_patterns_enabled') && bank_ref_patterns_enabled())\n\t\t\tbank_ref_patterns_try_set_form_ref(ST_CUSTPAYMENT, get_post('bank_account'),\n\t\t\t\tget_post('DateBanked'), isset(\$_POST['AddPaymentItem']), true);\n\t\telse\n\t\t\t\$_POST['ref'] = \$Refs->get_next(ST_CUSTPAYMENT, null, array(\n\t\t\t\t'customer' => get_post('customer_id'), 'date' => get_post('DateBanked')));\n\t}",
		),
		array(
			'check' => "array('date' => get_post('DateBanked'), 'bank_account' => get_post('bank_account'))",
			'old'   => "ref_row(_(\"Reference:\"), 'ref','' , null, '', ST_CUSTPAYMENT);",
			'new'   => "ref_row(_(\"Reference:\"), 'ref','' , null, '', ST_CUSTPAYMENT,\n\t\tarray('date' => get_post('DateBanked'), 'bank_account' => get_post('bank_account')));",
		),
		array(
			'check' => "bank_ref_patterns_try_set_form_ref(ST_CUSTPAYMENT, get_post('bank_account'),\n\t\t\tget_post('DateBanked'), true, true)",
			'old'   => "\tif (!check_reference(\$_POST['ref'], ST_CUSTPAYMENT, @\$_POST['trans_no'])) {",
			'new'   => "\tif (!\$_SESSION['alloc']->trans_no && function_exists('bank_ref_patterns_enabled') && bank_ref_patterns_enabled()) {\n\t\tif (!bank_ref_patterns_try_set_form_ref(ST_CUSTPAYMENT, get_post('bank_account'),\n\t\t\tget_post('DateBanked'), true, true))\n\t\t\treturn false;\n\t}\n\n\tif (!check_reference(\$_POST['ref'], ST_CUSTPAYMENT, @\$_POST['trans_no'])) {",
		),
	), $check_only);

	$ok = $ok && bank_ref_patterns_patch_file($supp_pay, array(
		array(
			'check' => "bank_ref_patterns_form_ref(ST_SUPPAYMENT",
			'old'   => "    ref_row(_(\"Reference:\"), 'ref', '', \$Refs->get_next(ST_SUPPAYMENT, null, \n    \tarray('supplier'=>get_post('supplier_id'), 'date'=>get_post('DatePaid'))), false, ST_SUPPAYMENT);",
			'new'   => "    \$supp_ref = \$Refs->get_next(ST_SUPPAYMENT, null,\n    \tarray('supplier'=>get_post('supplier_id'), 'date'=>get_post('DatePaid')));\n    if (function_exists('bank_ref_patterns_form_ref'))\n    \t\$supp_ref = bank_ref_patterns_form_ref(ST_SUPPAYMENT, get_post('bank_account'),\n    \t\tget_post('DatePaid'), \$supp_ref);\n    ref_row(_(\"Reference:\"), 'ref', '', \$supp_ref, false, ST_SUPPAYMENT,\n    \tarray('date' => get_post('DatePaid'), 'bank_account' => get_post('bank_account')));",
		),
		array(
			'check' => "bank_ref_patterns_try_set_form_ref(ST_SUPPAYMENT",
			'old'   => "\tif (!check_reference(\$_POST['ref'], ST_SUPPAYMENT))",
			'new'   => "\tif (function_exists('bank_ref_patterns_enabled') && bank_ref_patterns_enabled()) {\n\t\tif (!bank_ref_patterns_try_set_form_ref(ST_SUPPAYMENT, get_post('bank_account'),\n\t\t\tget_post('DatePaid'), isset(\$_POST['ProcessSuppPayment']), true))\n\t\t\treturn false;\n\t}\n\n\tif (!check_reference(\$_POST['ref'], ST_SUPPAYMENT))",
		),
	), $check_only);

	$ok = $ok && bank_ref_patterns_patch_file($bank_ui, array(
		array(
			'check' => "array('date' => get_post('date_'), 'bank_account' => get_post('bank_account'))",
			'old'   => "\tref_row(_(\"Reference:\"), 'ref', '', \$order->reference, false, \$order->trans_type, get_post('date_'));",
			'new'   => "\tref_row(_(\"Reference:\"), 'ref', '', \$order->reference, false, \$order->trans_type,\n\t\tarray('date' => get_post('date_'), 'bank_account' => get_post('bank_account')));",
		),
	), $check_only);

	$ok = $ok && bank_ref_patterns_patch_file($forms_setup, array(
		array(
			'check' => "elseif (file_exists(\$path_to_root . \"/extensions/bank_ref_patterns/bank_ref_patterns.inc\"))",
			'old'   => "include_once(\$path_to_root . \"/includes/ui.inc\");",
			'new'   => "include_once(\$path_to_root . \"/includes/ui.inc\");\nif (file_exists(\$path_to_root . \"/modules/bank_ref_patterns/bank_ref_patterns.inc\"))\n\tinclude_once(\$path_to_root . \"/modules/bank_ref_patterns/bank_ref_patterns.inc\");\nelseif (file_exists(\$path_to_root . \"/extensions/bank_ref_patterns/bank_ref_patterns.inc\"))\n\tinclude_once(\$path_to_root . \"/extensions/bank_ref_patterns/bank_ref_patterns.inc\");",
		),
		array(
			'check' => "elseif (file_exists(\$path_to_root . \"/extensions/bank_ref_patterns/bank_ref_patterns.inc\"))",
			'old'   => "if (file_exists(\$path_to_root . \"/modules/bank_ref_patterns/bank_ref_patterns.inc\"))\n\tinclude_once(\$path_to_root . \"/modules/bank_ref_patterns/bank_ref_patterns.inc\");\nif (file_exists(\$path_to_root . \"/extensions/bank_ref_patterns/bank_ref_patterns.inc\"))\n\tinclude_once(\$path_to_root . \"/extensions/bank_ref_patterns/bank_ref_patterns.inc\");",
			'new'   => "if (file_exists(\$path_to_root . \"/modules/bank_ref_patterns/bank_ref_patterns.inc\"))\n\tinclude_once(\$path_to_root . \"/modules/bank_ref_patterns/bank_ref_patterns.inc\");\nelseif (file_exists(\$path_to_root . \"/extensions/bank_ref_patterns/bank_ref_patterns.inc\"))\n\tinclude_once(\$path_to_root . \"/extensions/bank_ref_patterns/bank_ref_patterns.inc\");",
		),
		array(
			'check' => "if (function_exists('bank_ref_patterns_forms_setup_hint'))",
			'old'   => "page(_(\$help_context = \"Transaction References\"));",
			'new'   => "page(_(\$help_context = \"Transaction References\"));\nif (function_exists('bank_ref_patterns_forms_setup_hint'))\n\tbank_ref_patterns_forms_setup_hint();",
		),
	), $check_only);

	$ok = $ok && bank_ref_patterns_patch_file($reflines_db, array(
		array(
			'check' => "\t\t\t\tif (!is_numeric(\$ph))\n\t\t\t\t\t\$ph = strtoupper(\$ph);",
			'old'   => "\t\t\tforeach(\$match[1] as \$ph) {\n\t\t\t\tif (is_numeric(\$ph))",
			'new'   => "\t\t\tforeach(\$match[1] as \$ph) {\n\t\t\t\tif (!is_numeric(\$ph))\n\t\t\t\t\t\$ph = strtoupper(\$ph);\n\t\t\t\tif (is_numeric(\$ph))",
		),
	), $check_only);

	return $ok;
}

/** SQL updates map for hooks::update_databases(). */
function bank_ref_patterns_sql_updates()
{
	return array(
		'bank_ref_patterns.sql' => array('bank_ref_pattern_config', 'id', null),
	);
}

/** Extension id key in $installed_extensions arrays, or null. */
function bank_ref_patterns_extension_key($extensions = null)
{
	if ($extensions === null) {
		if (!function_exists('get_company_extensions')) {
			$inc = bank_ref_patterns_fa_root() . '/admin/db/company_db.inc';
			if (is_file($inc))
				include_once($inc);
		}
		if (function_exists('get_company_extensions'))
			$extensions = get_company_extensions(-1);
		else
			return null;
	}
	$our_path = bank_ref_patterns_rel_path();
	foreach ($extensions as $id => $ext) {
		if (@$ext['package'] === 'bank_ref_patterns')
			return $id;
		if ($our_path !== '' && bank_ref_patterns_norm_path(@$ext['path']) === $our_path)
			return $id;
		if (@$ext['path'] === 'modules/bank_ref_patterns' || @$ext['path'] === 'extensions/bank_ref_patterns')
			return $id;
	}
	return null;
}

/**
 * Mark extension active (or inactive) in root and every company installed_extensions.php.
 */
function bank_ref_patterns_set_active_all_companies($active = true)
{
	global $db_connections;

	$fa_root = bank_ref_patterns_fa_root();
	if (!function_exists('get_company_extensions')) {
		include_once($fa_root . '/admin/db/company_db.inc');
	}
	if (!function_exists('write_extensions')) {
		include_once($fa_root . '/admin/db/maintenance_db.inc');
	}

	$root_exts = get_company_extensions(-1);
	$key = bank_ref_patterns_extension_key($root_exts);
	if ($key === null)
		return false;

	$rel = bank_ref_patterns_rel_path();
	if ($rel !== '')
		$root_exts[$key]['path'] = $rel;

	$root_exts[$key]['active'] = $active ? true : false;
	if (!write_extensions($root_exts, -1))
		return false;

	$cnt = max(1, count_array($db_connections));
	for ($i = 0; $i < $cnt; $i++) {
		$company_exts = get_company_extensions($i);
		if (!isset($company_exts[$key]))
			$company_exts[$key] = $root_exts[$key];
		else {
			$company_exts[$key]['active'] = $active ? true : false;
			if ($rel !== '')
				$company_exts[$key]['path'] = $rel;
		}
		if (!write_extensions($company_exts, $i))
			return false;
	}
	return true;
}

/**
 * Runs after FA writes installed_extensions (local/repo install). Activates for all companies.
 */
function bank_ref_patterns_shutdown_activate_all_companies()
{
	bank_ref_patterns_set_active_all_companies(true);
}

/**
 * Create extension tables for one company when missing (e.g. new company copied from root).
 * Does not switch DB when already logged into that company.
 */
function bank_ref_patterns_ensure_company_provisioned($company = null)
{
	global $db_connections;

	if (!function_exists('db_import')) {
		$inc = bank_ref_patterns_fa_root() . '/admin/db/maintenance_db.inc';
		if (is_file($inc))
			include_once($inc);
	}

	if ($company === null) {
		if (!function_exists('user_company'))
			return false;
		$company = user_company();
	}
	if (!isset($db_connections[$company]))
		return false;

	if (bank_ref_patterns_tables_ready()) {
		bank_ref_patterns_ensure_schema();
		return true;
	}

	$sql_file = __DIR__ . '/sql/bank_ref_patterns.sql';
	$switched = false;
	$restore = function_exists('user_company') ? user_company() : 0;

	if (function_exists('user_company') && user_company() != $company) {
		set_global_connection($company);
		$switched = true;
	}

	$ok = db_import($sql_file, $db_connections[$company]);

	if ($ok) {
		bank_ref_patterns_clear_config_cache();
		bank_ref_patterns_apply_enabled_state();
	}

	if ($switched) {
		db_close();
		set_global_connection($restore);
	}

	return (bool)$ok;
}

/** Per-company reflines alignment after tables exist (install / activate). */
function bank_ref_patterns_finalize_company_state($company, $check_only = false)
{
	if ($check_only)
		return true;

	set_global_connection($company);
	bank_ref_patterns_clear_config_cache();
	if (bank_ref_patterns_tables_ready())
		bank_ref_patterns_apply_enabled_state();
	db_close();
	set_global_connection(0);
	return true;
}

/**
 * Shared install/activate body: patch core once, then finalize every company in config_db.
 */
function bank_ref_patterns_setup_all_companies($check_only = false)
{
	global $db_connections;

	if (!bank_ref_patterns_apply_core_patches($check_only))
		return false;

	foreach (array_keys($db_connections) as $comp) {
		if (!bank_ref_patterns_finalize_company_state($comp, $check_only))
			return false;
	}
	return true;
}

function bank_ref_patterns_forms_setup_hint()
{
	display_note(
		_('Addon note: {CUR} is supported for Bank Payment, Bank Deposit, Customer Payment, and Supplier Payment reference patterns.'),
		0, 0, "class='small'"
	);
}
