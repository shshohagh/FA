<?php
/**********************************************************************
 * Hooks for Bank reference patterns extension.
 * Lives under extensions/ (not modules/) for packaging — SQL path overridden below.
 ***********************************************************************/

class hooks_bank_ref_patterns extends hooks
{
	function __construct()
	{
		$this->module_name = 'bank_ref_patterns';
	}

	/**
	 * FrontAccounting core loads SQL from modules/{package}/sql/. We keep the extension in
	 * extensions/bank_ref_patterns/, so import SQL from this directory instead.
	 */
	function update_databases($comp, $updates, $check_only = false)
	{
		global $db_connections;

		if ($comp == -1)
			$conn = $db_connections;
		else
			$conn = array($comp => $db_connections[$comp]);

		$result = true;
		$sql_dir = __DIR__ . DIRECTORY_SEPARATOR . 'sql' . DIRECTORY_SEPARATOR;

		foreach ($conn as $coy => $con)
		{
			set_global_connection($coy);
			foreach ($updates as $file => $update)
			{
				$table = @$update[0];
				$field = @$update[1];
				$properties = @$update[2];

				$ok = check_table($con['tbpref'], $table, $field, $properties) == 0;

				if (!$check_only && !$ok)
					$ok = db_import($sql_dir . $file, $con);

				$result &= $ok;
				if (!$result)
					break;
			}
			db_close();
			if (!$result)
				break;
		}
		set_global_connection(0);

		return $result;
	}

	function install_options($app)
	{
		global $path_to_root;

		// SA_BANKACCOUNT — same as GL → Maintenance → Bank accounts (no extra extension role).
		if ($app->id == 'GL')
			$app->add_rapp_function(2, _("&Transaction reference patterns"),
				$path_to_root . '/extensions/bank_ref_patterns/bank_ref_patterns_setup.php?', 'SA_BANKACCOUNT', MENU_MAINTENANCE);
	}

	function pre_header($fun_args)
	{
		include_once __DIR__ . '/bank_ref_patterns.inc';
		bank_ref_patterns_try_pre_header();
	}

	function db_prewrite(&$args, $trans_type)
	{
		include_once __DIR__ . '/bank_ref_patterns.inc';
		bank_ref_patterns_try_db_prewrite($args, $trans_type);
		return true;
	}

	function install_extension($check_only = true)
	{
		$updates = array(
			'bank_ref_patterns.sql' => array('bank_ref_pattern_config', 'id', null),
		);
		if (!$this->update_databases(-1, $updates, $check_only))
			return false;
		if ($check_only)
			return true;

		global $db_connections;
		include_once __DIR__ . '/bank_ref_patterns.inc';
		foreach (array_keys($db_connections) as $comp)
		{
			set_global_connection($comp);
			if (!bank_ref_patterns_apply_core_patches(false)) {
				set_global_connection(0);
				return false;
			}
			bank_ref_patterns_clear_config_cache();
			bank_ref_patterns_apply_enabled_state();
			db_close();
		}
		set_global_connection(0);
		return true;
	}

	function uninstall_extension($check_only = true)
	{
		if ($check_only)
			return true;

		global $db_connections;
		include_once __DIR__ . '/bank_ref_patterns.inc';
		foreach (array_keys($db_connections) as $comp)
		{
			set_global_connection($comp);
			bank_ref_patterns_clear_config_cache();
			bank_ref_patterns_patch_reflines_remove();
			db_close();
		}
		set_global_connection(0);
		return true;
	}

	function activate_extension($company, $check_only = true)
	{
		$updates = array(
			'bank_ref_patterns.sql' => array('bank_ref_pattern_config', 'id', null),
		);
		if (!$this->update_databases($company, $updates, $check_only))
			return false;
		if ($check_only)
			return true;

		include_once __DIR__ . '/bank_ref_patterns.inc';
		set_global_connection($company);
		if (!bank_ref_patterns_apply_core_patches(false)) {
			set_global_connection(0);
			return false;
		}
		bank_ref_patterns_clear_config_cache();
		bank_ref_patterns_apply_enabled_state();
		set_global_connection(0);
		return true;
	}

	function deactivate_extension($company, $check_only = true)
	{
		if ($check_only)
			return true;

		include_once __DIR__ . '/bank_ref_patterns.inc';
		set_global_connection($company);
		bank_ref_patterns_clear_config_cache();
		bank_ref_patterns_patch_reflines_remove();
		set_global_connection(0);
		return true;
	}
}
