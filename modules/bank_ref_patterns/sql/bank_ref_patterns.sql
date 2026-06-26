-- Bank reference patterns extension: configuration and per-period sequences

CREATE TABLE IF NOT EXISTS `0_bank_ref_pattern_config` (
  `id` int(11) NOT NULL AUTO_INCREMENT,
  `sequence_mode` char(1) NOT NULL DEFAULT 'A',
  `payment_pattern` varchar(80) NOT NULL DEFAULT '{YYYY}{MM}{003}{CUR}',
  `deposit_pattern` varchar(80) NOT NULL DEFAULT '{YYYY}{MM}{003}{CUR}',
  `memo` varchar(200) NOT NULL DEFAULT '',
  `refl_pay_id` int(11) NOT NULL DEFAULT 0,
  `refl_dep_id` int(11) NOT NULL DEFAULT 0,
  `refl_custpay_id` int(11) NOT NULL DEFAULT 0,
  `refl_suppay_id` int(11) NOT NULL DEFAULT 0,
  `saved_pay_pattern` varchar(35) NOT NULL DEFAULT '',
  `saved_dep_pattern` varchar(35) NOT NULL DEFAULT '',
  `saved_custpay_pattern` varchar(35) NOT NULL DEFAULT '',
  `saved_suppay_pattern` varchar(35) NOT NULL DEFAULT '',
  `enabled` tinyint(1) NOT NULL DEFAULT '0',
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

INSERT INTO `0_bank_ref_pattern_config` (`id`, `sequence_mode`, `payment_pattern`, `deposit_pattern`, `enabled`)
VALUES (1, 'A', '{YYYY}{MM}{003}{CUR}', '{YYYY}{MM}{003}{CUR}', 0)
ON DUPLICATE KEY UPDATE `id` = `id`;

CREATE TABLE IF NOT EXISTS `0_bank_ref_sequence` (
  `trans_type` int(11) NOT NULL,
  `yyyymm` char(6) NOT NULL,
  `curr_code` char(3) NOT NULL DEFAULT '',
  `last_seq` int(11) NOT NULL DEFAULT 0,
  PRIMARY KEY (`trans_type`, `yyyymm`, `curr_code`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;
