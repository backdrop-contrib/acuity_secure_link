<?php

/**
 * @file
 * Admin listing and revoke confirmation for Acuity Secure Link.
 */

/**
 * Page callback: admin listing of all secure links.
 */
function acuity_secure_link_admin_list(): array {
  $types = acuity_secure_link_type_info();
  $links = acuity_secure_link_list();

  $header = [
    t('ID'),
    t('Label'),
    t('Type'),
    t('Payload'),
    t('Created'),
    t('Expires'),
    t('Opens'),
    t('Status'),
    t('Operations'),
  ];

  $rows = [];
  foreach ($links as $link) {
    $status = _acuity_secure_link_status($link);

    // Token-encrypted payloads cannot be read without the raw token —
    // that is the point. Plain grants get a truncated preview.
    if (str_starts_with($link->payload, 'tok:')) {
      $payload_summary = t('Encrypted (token-derived key)');
    }
    elseif ($link->payload === '') {
      $payload_summary = t('Destroyed');
    }
    else {
      $payload_summary = truncate_utf8($link->payload, 60, FALSE, TRUE);
    }

    $type_label = isset($types[$link->type]['label']) ? $types[$link->type]['label'] : $link->type;

    $operations = [];
    if ($status === 'active') {
      $operations[] = l(t('Revoke'), 'admin/config/acuity-utils/acuity_secure_link/revoke/' . $link->id);
    }
    // Delete is always available — links persist in this listing until an
    // administrator removes them.
    $operations[] = l(t('Delete'), 'admin/config/acuity-utils/acuity_secure_link/delete/' . $link->id);

    $rows[] = [
      $link->id,
      check_plain($link->label),
      check_plain($type_label),
      check_plain($payload_summary),
      format_date($link->created, 'short'),
      $link->expires > 0 ? format_date($link->expires, 'short') : t('Never'),
      // How many times the content has been opened. For secure messages that is
      // each reveal; for other types, each visit. Shows "N of max" when the
      // link carries a maximum-open limit.
      (int) $link->max_views > 0
        ? t('@count of @max', ['@count' => (int) $link->view_count, '@max' => (int) $link->max_views])
        : (string) (int) $link->view_count,
      _acuity_secure_link_status_label($status),
      implode(' ', $operations),
    ];
  }

  $build['intro'] = [
    '#markup' => '<p>' . t('Link URLs are shown only at creation and cannot be recovered from this listing — only a hash of each token is stored. Used links are kept here for audit until you delete them; unopened links that expire or are revoked are purged by cron after the grace period.') . '</p>',
  ];
  $build['table'] = [
    '#theme' => 'table',
    '#header' => $header,
    '#rows' => $rows,
    '#empty' => t('No secure links exist.'),
  ];
  return $build;
}

/**
 * Returns a link's status: 'active', 'revoked', 'spent', 'expired', or
 * 'exhausted'.
 */
function _acuity_secure_link_status(object $link): string {
  if ((int) $link->revoked !== 0) {
    return 'revoked';
  }
  // A consumed burn-on-read link. Takes precedence over expiry — "Used" is
  // more informative than "Expired" for a link the recipient actually opened.
  if ((int) $link->spent !== 0) {
    return 'spent';
  }
  if ((int) $link->expires > 0 && REQUEST_TIME > (int) $link->expires) {
    return 'expired';
  }
  if ((int) $link->max_views > 0 && (int) $link->view_count >= (int) $link->max_views) {
    return 'exhausted';
  }
  return 'active';
}

/**
 * Human label for a status id.
 */
function _acuity_secure_link_status_label(string $status): string {
  $labels = [
    'active' => t('Active'),
    'revoked' => t('Revoked'),
    'spent' => t('Used'),
    'expired' => t('Expired'),
    'exhausted' => t('Open limit reached'),
  ];
  return $labels[$status] ?? $status;
}

/**
 * Form callback: confirm revocation of a link.
 */
function acuity_secure_link_revoke_confirm(array $form, array &$form_state, object $link): array {
  $form_state['link'] = $link;
  return confirm_form(
    $form,
    t('Revoke secure link %label?', ['%label' => $link->label !== '' ? $link->label : ('#' . $link->id)]),
    'admin/config/acuity-utils/acuity_secure_link',
    t('The link stops working immediately. This cannot be undone — the URL cannot be reissued, only a new link created.'),
    t('Revoke'),
    t('Cancel')
  );
}

/**
 * Submit handler for the revoke confirmation.
 */
function acuity_secure_link_revoke_confirm_submit(array $form, array &$form_state): void {
  $link = $form_state['link'];
  acuity_secure_link_revoke((int) $link->id);
  backdrop_set_message(t('Secure link %label has been revoked.', ['%label' => $link->label !== '' ? $link->label : ('#' . $link->id)]));
  $form_state['redirect'] = 'admin/config/acuity-utils/acuity_secure_link';
}

/**
 * Form callback: confirm permanent deletion of a link.
 */
function acuity_secure_link_delete_confirm(array $form, array &$form_state, object $link): array {
  $form_state['link'] = $link;
  return confirm_form(
    $form,
    t('Delete secure link %label?', ['%label' => $link->label !== '' ? $link->label : ('#' . $link->id)]),
    'admin/config/acuity-utils/acuity_secure_link',
    t('The audit row and any stored artifacts (e.g. an encrypted attachment) are permanently removed. This cannot be undone.'),
    t('Delete'),
    t('Cancel')
  );
}

/**
 * Submit handler for the delete confirmation.
 */
function acuity_secure_link_delete_confirm_submit(array $form, array &$form_state): void {
  $link = $form_state['link'];
  acuity_secure_link_delete((int) $link->id);
  backdrop_set_message(t('Secure link %label has been deleted.', ['%label' => $link->label !== '' ? $link->label : ('#' . $link->id)]));
  $form_state['redirect'] = 'admin/config/acuity-utils/acuity_secure_link';
}
