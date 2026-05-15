<?php
/**********************************************************************
 * Bank payment/deposit reference patterns — helper functions (extension).
 ***********************************************************************/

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

	if ($bank_account_id === null || $bank_account_id === '' || !$date_sql)
		return null;

	if (!function_exists('get_bank_account_currency'))
		include_once($path_to_root . "/includes/banking.inc");

	$cfg = bank_ref_patterns_get_config();
	$pattern = ($trans_type == ST_BANKPAYMENT)
		? $cfg['payment_pattern']
		: $cfg['deposit_pattern'];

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
 * Runs for every user on gl_bank.php — no extra role check; only FA’s usual payment/deposit
 * rights apply.
 */
function bank_ref_patterns_try_pre_header()
{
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
	if ($trans_type != ST_BANKPAYMENT && $trans_type != ST_BANKDEPOSIT)
		return;
	if (!bank_ref_patterns_enabled())
		return;

	// Keep existing references on edits.
	if (!empty($args->trans_no))
		return;

	$ref = trim((string)$args->ref);
	if ($ref !== '' && strtoupper($ref) !== 'AUTO')
		return;

	if (!isset($args->from_account) || $args->from_account === '' || empty($args->date_))
		return;

	$date_sql = date2sql($args->date_);
	$new_ref = bank_ref_patterns_build($trans_type, $args->from_account, $date_sql, true);
	if ($new_ref !== null && $new_ref !== '')
		$args->ref = $new_ref;
}

/** Legacy refline pattern so any non-empty reference passes validation. */
define('BANK_REF_LEGACY_PATTERN', 'AUTO');

/**
 * Point default bank payment/deposit reflines to a legacy pattern and backup originals.
 */
function bank_ref_patterns_patch_reflines_install()
{
	/* payment */
	$sql = "SELECT id, pattern FROM " . TB_PREF . "reflines WHERE trans_type=" . ST_BANKPAYMENT
		. " AND `default`=1 AND inactive=0 ORDER BY id ASC LIMIT 1";
	$res = db_query($sql, "refline payment");
	if ($pay = db_fetch($res))
	{
		$upd = "UPDATE " . TB_PREF . "bank_ref_pattern_config SET refl_pay_id=" . db_escape($pay['id']);
		if ($pay['pattern'] != BANK_REF_LEGACY_PATTERN)
			$upd .= ", saved_pay_pattern=" . db_escape($pay['pattern']);
		$upd .= " WHERE id=1";
		db_query($upd, "cfg pay");
		db_query("UPDATE " . TB_PREF . "reflines SET pattern=" . db_escape(BANK_REF_LEGACY_PATTERN)
			. ", description=" . db_escape(_("Automatic (bank ref patterns extension)"))
			. " WHERE id=" . db_escape($pay['id']), "patch refline payment");
	}
	/* deposit */
	$sql = "SELECT id, pattern FROM " . TB_PREF . "reflines WHERE trans_type=" . ST_BANKDEPOSIT
		. " AND `default`=1 AND inactive=0 ORDER BY id ASC LIMIT 1";
	$res = db_query($sql, "refline deposit");
	if ($dep = db_fetch($res))
	{
		$upd = "UPDATE " . TB_PREF . "bank_ref_pattern_config SET refl_dep_id=" . db_escape($dep['id']);
		if ($dep['pattern'] != BANK_REF_LEGACY_PATTERN)
			$upd .= ", saved_dep_pattern=" . db_escape($dep['pattern']);
		$upd .= " WHERE id=1";
		db_query($upd, "cfg dep");
		db_query("UPDATE " . TB_PREF . "reflines SET pattern=" . db_escape(BANK_REF_LEGACY_PATTERN)
			. ", description=" . db_escape(_("Automatic (bank ref patterns extension)"))
			. " WHERE id=" . db_escape($dep['id']), "patch refline deposit");
	}
}

function bank_ref_patterns_patch_reflines_remove()
{
	$cfg = bank_ref_patterns_get_config();
	if (!empty($cfg['refl_pay_id']) && @$cfg['saved_pay_pattern'] !== '')
	{
		db_query("UPDATE " . TB_PREF . "reflines SET pattern=" . db_escape($cfg['saved_pay_pattern'])
			. ", description='' WHERE id=" . db_escape($cfg['refl_pay_id']), "restore refline pay");
	}
	if (!empty($cfg['refl_dep_id']) && @$cfg['saved_dep_pattern'] !== '')
	{
		db_query("UPDATE " . TB_PREF . "reflines SET pattern=" . db_escape($cfg['saved_dep_pattern'])
			. ", description='' WHERE id=" . db_escape($cfg['refl_dep_id']), "restore refline dep");
	}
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

function bank_ref_patterns_forms_setup_hint()
{
	display_note(
		_('Addon note: {CUR} is supported for Bank Payment and Bank Deposit reference patterns.'),
		0, 0, "class='small'"
	);
}
