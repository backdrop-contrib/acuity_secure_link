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
  $result = _acuity_secure_link_resolve_page($token);
  if ($result === MENU_NOT_FOUND) {
    // Core logs the path of a 404, and this one may be a live link (flood
    // lockout) or close to one (a mistyped copy).
    acuity_secure_link_hide_token(TRUE);
  }
  return $result;
}

/**
 * Does the work of acuity_secure_link_resolve_page().
 */
function _acuity_secure_link_resolve_page(string $token) {
  // Tokens travel in URLs: don't leak them via Referer, don't let search
  // engines index the pages, and never serve resolved content (or the 404)
  // from the anonymous page cache.
  backdrop_add_http_header('Referrer-Policy', 'no-referrer');
  backdrop_add_http_header('X-Robots-Tag', 'noindex, nofollow');
  backdrop_add_http_header('Cache-Control', 'no-store, no-cache, must-revalidate, private');
  backdrop_page_is_cacheable(FALSE);

  $config = config('acuity_secure_link.settings');
  $threshold = (int) ($config->get('flood_threshold') ?? 15);
  $window = (int) ($config->get('flood_window') ?? 3600);

  // Flood check before any database lookup.
  if (!flood_is_allowed('acuity_secure_link_resolve', $threshold, $window)) {
    _acuity_secure_link_watchdog('Resolution blocked by flood control for @ip.', ['@ip' => ip_address()], WATCHDOG_WARNING);
    return MENU_NOT_FOUND;
  }

  // Validate first without counting: who counts depends on the link's type.
  $link = acuity_secure_link_resolve($token, FALSE);
  $types = acuity_secure_link_type_info();
  if ($link) {
    if (!empty($types[$link->type]['consumer counts opens'])) {
      // The consumer takes the open when it shows the content. Here, only
      // refuse a link that has none left.
      if ((int) $link->max_views > 0 && (int) $link->view_count >= (int) $link->max_views) {
        $link = FALSE;
      }
    }
    // Otherwise an open is a link VISIT (GET). A form POST back to this same
    // URL is part of that visit, so it does not count again.
    elseif (($_SERVER['REQUEST_METHOD'] ?? 'GET') === 'GET' && !acuity_secure_link_consume($link)) {
      $link = FALSE;
    }
  }
  if (!$link) {
    flood_register_event('acuity_secure_link_resolve', $window);
    _acuity_secure_link_watchdog('Failed resolution attempt from @ip.', ['@ip' => ip_address()], WATCHDOG_NOTICE);
    return MENU_NOT_FOUND;
  }

  if (!isset($types[$link->type]['render callback'])) {
    _acuity_secure_link_watchdog('Link @id has type @type but no consumer registers that type.', [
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
    _acuity_secure_link_watchdog('Render callback @cb for type @type is not callable.', [
      '@cb' => is_string($callback) ? $callback : '(closure)',
      '@type' => $link->type,
    ], WATCHDOG_ERROR);
    return MENU_NOT_FOUND;
  }

  return $callback($link, $link->payload);
}
