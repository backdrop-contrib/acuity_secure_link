<?php

/**
 * @file
 * Public resolution endpoint for Acuity Secure Link.
 */

/**
 * Page callback: s/{token} — resolve a token and dispatch to its consumer.
 *
 * Unknown, expired, revoked, and over-limit tokens all return a uniform 404
 * so a requester cannot distinguish "never existed" from "no longer valid".
 */
function acuity_secure_link_resolve_page(string $token) {
  // Tokens travel in URLs: don't leak them via Referer, don't let search
  // engines index the pages, and never serve resolved content (or the 404)
  // from the anonymous page cache.
  backdrop_add_http_header('Referrer-Policy', 'no-referrer');
  backdrop_add_http_header('X-Robots-Tag', 'noindex, nofollow');
  backdrop_page_is_cacheable(FALSE);

  $config = config('acuity_secure_link.settings');
  $threshold = (int) ($config->get('flood_threshold') ?? 15);
  $window = (int) ($config->get('flood_window') ?? 3600);

  // Flood check before any database lookup.
  if (!flood_is_allowed('acuity_secure_link_resolve', $threshold, $window)) {
    watchdog('acuity_secure_link', 'Resolution blocked by flood control for @ip.', ['@ip' => ip_address()], WATCHDOG_WARNING);
    return MENU_NOT_FOUND;
  }

  // An open is a link VISIT (GET). A form POST back to this same URL — e.g. a
  // consumer's two-step reveal — is part of the same visit, so it must not
  // count as another open (nor be blocked by the open limit).
  $count_open = (($_SERVER['REQUEST_METHOD'] ?? 'GET') === 'GET');
  $link = acuity_secure_link_resolve($token, $count_open);
  if (!$link) {
    flood_register_event('acuity_secure_link_resolve', $window);
    watchdog('acuity_secure_link', 'Failed resolution attempt from @ip.', ['@ip' => ip_address()], WATCHDOG_NOTICE);
    return MENU_NOT_FOUND;
  }

  $types = acuity_secure_link_type_info();
  if (!isset($types[$link->type]['render callback'])) {
    watchdog('acuity_secure_link', 'Link @id has type @type but no consumer registers that type.', [
      '@id' => $link->id,
      '@type' => $link->type,
    ], WATCHDOG_ERROR);
    return MENU_NOT_FOUND;
  }

  $info = $types[$link->type];
  if (!empty($info['file'])) {
    $path = !empty($info['file path']) ? $info['file path'] : backdrop_get_path('module', $info['module']);
    require_once BACKDROP_ROOT . '/' . $path . '/' . $info['file'];
  }

  $callback = $info['render callback'];
  if (!is_callable($callback)) {
    watchdog('acuity_secure_link', 'Render callback @cb for type @type is not callable.', [
      '@cb' => is_string($callback) ? $callback : '(closure)',
      '@type' => $link->type,
    ], WATCHDOG_ERROR);
    return MENU_NOT_FOUND;
  }

  return $callback($link, $link->payload);
}
