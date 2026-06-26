<?php
/**********************************************************************
 * Hooks for Bank reference patterns extension.
 ***********************************************************************/

class hooks_bank_ref_patterns extends hooks
{
	function __construct()
	{
		$this->module_name = 'bank_ref_patterns';
	}

	/**
	 * SQL lives under modules/bank_ref_patterns/sql/ (not only modules/{name}/sql default).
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

		include_once __DIR__ . '/bank_ref_patterns.inc';
		bank_ref_patterns_ensure_company_provisioned();

		if ($app->id == 'GL')
			$app->add_rapp_function(2, _("&Transaction reference patterns"),
				bank_ref_patterns_setup_menu_url(), 'SA_BANKACCOUNT', MENU_MAINTENANCE);
	}

	function pre_header($fun_args)
	{
		include_once __DIR__ . '/bank_ref_patterns.inc';
		bank_ref_patterns_try_pre_header();
	}

	function db_prewrite(&$args, $trans_type)
	{
		include_once __DIR__ . '/bank_ref_patterns.inc';
		bank_ref_patterns_ensure_company_provisioned();
		bank_ref_patterns_try_db_prewrite($args, $trans_type);
		return true;
	}

	/**
	 * Install: schema for every company, core patches once, enable all companies.
	 * FA writes installed_extensions after this hook; shutdown sets active on all companies.
	 */
	function install_extension($check_only = true)
	{
		include_once __DIR__ . '/bank_ref_patterns.inc';
		$updates = bank_ref_patterns_sql_updates();
		if (!$this->update_databases(-1, $updates, $check_only))
			return false;
		if ($check_only)
			return true;

		if (!bank_ref_patterns_setup_all_companies(false))
			return false;

		register_shutdown_function('bank_ref_patterns_shutdown_activate_all_companies');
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
		bank_ref_patterns_set_active_all_companies(false);
		return true;
	}

	function activate_extension($company, $check_only = true)
	{
		include_once __DIR__ . '/bank_ref_patterns.inc';
		$updates = bank_ref_patterns_sql_updates();
		if (!$this->update_databases($company, $updates, $check_only))
			return false;
		if ($check_only)
			return true;

		if (!bank_ref_patterns_apply_core_patches(false))
			return false;
		if (!bank_ref_patterns_finalize_company_state($company, false))
			return false;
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
