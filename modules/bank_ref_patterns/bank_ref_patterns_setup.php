<?php
/**********************************************************************
 * Configuration: bank payment / deposit reference patterns.
 ***********************************************************************/
include_once(__DIR__ . '/bank_ref_patterns.inc');

$page_security = 'SA_BANKACCOUNT';
$path_to_root = bank_ref_patterns_path_to_root_for_script();
include_once($path_to_root . '/includes/session.inc');
include_once($path_to_root . '/includes/date_functions.inc');
include_once($path_to_root . '/includes/ui.inc');
bank_ref_patterns_ensure_company_provisioned();

$help_context = 'Transaction reference patterns';
page(_($help_context), false, false, '', '');

display_note(
	_('There is no separate security area called "transaction reference".')
	. ' '
	. _('To use this page, enable "Bank accounts" for the user role (same permission as GL -> Maintenance -> Bank accounts):')
	. ' '
	. _('Setup -> Access setup -> Role -> Banking & GL configuration -> Bank accounts.'),
	0, 1,
	"class='important_note'"
);

//---------------------------------------------------------------------------------------------
function bank_ref_patterns_validate_pattern($pattern)
{
	if (!preg_match('/\{[0-9]+\}/', $pattern))
	{
		display_error(_('Pattern must contain exactly one numeric sequence token like {001} or {00001}.'));
		return false;
	}
	if (substr_count($pattern, '{') < 1)
	{
		display_error(_('Invalid pattern.'));
		return false;
	}
	return true;
}

function handle_submit()
{
	$mode = $_POST['sequence_mode'] === 'B' ? 'B' : 'A';
	$pay = trim($_POST['payment_pattern']);
	$dep = trim($_POST['deposit_pattern']);
	$en = (int)get_post('enabled', 0) ? 1 : 0;
	$memo = trim($_POST['memo_']);

	if (!bank_ref_patterns_validate_pattern($pay) || !bank_ref_patterns_validate_pattern($dep))
		return false;

	$sql = "UPDATE " . TB_PREF . "bank_ref_pattern_config SET sequence_mode=" . db_escape($mode)
		. ", payment_pattern=" . db_escape($pay) . ", deposit_pattern=" . db_escape($dep)
		. ", enabled=" . db_escape($en) . ", memo=" . db_escape($memo) . " WHERE id=1";
	db_query($sql, 'save bank ref config');
	bank_ref_patterns_clear_config_cache();
	bank_ref_patterns_apply_enabled_state();
	display_notification_centered(_('Settings saved.'));
	return true;
}

//---------------------------------------------------------------------------------------------
if (isset($_POST['Update']))
	handle_submit();

$cfg = bank_ref_patterns_get_config();
$custom_on = isset($cfg['enabled']) && (int)$cfg['enabled'] === 1;

start_form();

if ($custom_on)
	display_notification_centered(_('Current mode: ACTIVE - addon patterns are applied to bank payments, bank deposits, customer payments, and supplier payments.'));
else
	display_note(_('Current mode: STANDARD - core FrontAccounting references are used for those payment types.'));

start_table(TABLESTYLE2);

yesno_list_row(_('Use custom references for bank and AR/AP payments'), 'enabled',
	isset($cfg['enabled']) ? (int)$cfg['enabled'] : 0, _('Yes'), _('No'));

display_note(_('Turn off to use standard FrontAccounting reference rules. When on: supplier and bank payments use the payment pattern; customer payments and bank deposits use the deposit pattern.'));
display_heading(_('Sequence numbering'));
$mode_opts = array(
	'A' => _('Option A - separate sequence per currency (e.g. USD 001, SGD 001)'),
	'B' => _('Option B - shared sequence per month + currency suffix (e.g. 001USD, 002SGD, 003USD)'),
);
array_selector_row(_('Numbering mode:'), 'sequence_mode', @strtoupper($cfg['sequence_mode']) ?: 'A', $mode_opts);

display_heading(_('Patterns'));
label_row(_('Allowed tokens:'), '<span class="small_note">'
	. '{YYYY} {YY} {MM} {UU} ' . _('(user)') . ' {CUR} ' . _('(bank account currency)') . ', '
	. _('and one numeric block such as') . ' {001}</span>', "class='tableheader2'", "colspan=2");
text_row(_('Bank payment pattern (also supplier payments):'), 'payment_pattern', @$cfg['payment_pattern'], 50, 80);
text_row(_('Bank deposit pattern (also customer payments):'), 'deposit_pattern', @$cfg['deposit_pattern'], 50, 80);
textarea_row(_('Memo:'), 'memo_', @$cfg['memo'], 50, 3);

end_table(1);

submit_center('Update', _('Update'), true, false, 'default');

end_form();

display_note(_('Examples:') . ' <code>{YYYY}{MM}{003}{CUR}</code> -> 202604001USD (' . _('option A/B both append currency from the bank account') . '). '
	. _('Option B uses one running number per month for all currencies; option A maintains a separate counter per currency.'), 0, 0, "class='indent small'");

end_page();
