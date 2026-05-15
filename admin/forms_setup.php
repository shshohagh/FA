<?php
/**********************************************************************
    Copyright (C) FrontAccounting, LLC.
	Released under the terms of the GNU General Public License, GPL, 
	as published by the Free Software Foundation, either version 3 
	of the License, or (at your option) any later version.
    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  
    See the License here <http://www.gnu.org/licenses/gpl-3.0.html>.
***********************************************************************/
$page_security = 'SA_FORMSETUP';
$path_to_root="..";

include_once($path_to_root . "/includes/session.inc");
include_once('../includes/ui/class.reflines_crud.inc');

include_once($path_to_root . "/includes/ui.inc");
if (file_exists($path_to_root . "/modules/bank_ref_patterns/bank_ref_patterns.inc"))
	include_once($path_to_root . "/modules/bank_ref_patterns/bank_ref_patterns.inc");
elseif (file_exists($path_to_root . "/extensions/bank_ref_patterns/bank_ref_patterns.inc"))
	include_once($path_to_root . "/extensions/bank_ref_patterns/bank_ref_patterns.inc");

page(_($help_context = "Transaction References"));
if (function_exists('bank_ref_patterns_forms_setup_hint'))
	bank_ref_patterns_forms_setup_hint();

start_form();

$companies = new fa_reflines();

$companies->show();

end_form();

end_page();