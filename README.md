# Secure Link (Acuity Utils)
**Acuity Secure Link** - A generic tokenised secure-link engine for Backdrop CMS: scoped, expiring, revocable access through a single URL.

Acuity Secure Link is a module that provides the plumbing for secure message delivery a Secure Secret Link "magic link" features: create a link, deliver the URL, and the recipient, no account required, gets exactly the access the link grants, until it expires, is revoked, or reaches its open limit. The module deliberately does nothing user-facing by itself: consumer modules register link types via a hook and provide the page shown when a valid token resolves. The companion `acuity_secure_message` module (secret/document delivery) is the first consumer; site-specific consumers such as document-portal share links plug into the same engine.

## Beta Release Notes
As a beta release, the token engine, resolution endpoint, admin listing, and cron purge are fully functional and verified by CLI test harnesses plus live HTTPS checks (uniform 404s, flood lockout and recovery, security headers, burn-on-read cleanup). Before deploying to production, ensure your Backdrop CMS environment is running PHP 8.0+ and clear your system caches after installation to register the resolution route and admin menu items.

## Features

* **Tokens are never stored:** Each link is a 256-bit random token, base64url encoded (43 characters). Only its SHA-256 hash is stored - the working URL exists solely at creation time, so a database dump cannot be used to mint or reconstruct links.
* **Uniform 404 responses:** Unknown, expired, revoked, spent, and open-limit-reached tokens are indistinguishable to the requester - no oracle reveals whether a link ever existed.
* **Flood control:** The public `s/{token}` endpoint applies per-IP flood limits before any database lookup. Repeated bad tokens lock the requester out (verified: even valid links 404 during lockout). Thresholds are configurable.
* **Optional zero-knowledge payloads:** A link's payload can be encrypted with a key derived from the token itself (HKDF). Because the token is not stored, the server cannot decrypt the payload at rest - only the holder of the URL can. Used by secure messages; access-grant consumers keep plain payloads the server can enforce.
* **Consumer plugin architecture:** Register link types with `hook_acuity_secure_link_type_info()`; destroy secrets stored outside the payload with `hook_acuity_secure_link_wipe()` (link revoked, spent or expired); clean up per-link artifacts with `hook_acuity_secure_link_delete()`, invoked on manual delete and cron purge alike.
* **Dead secrets are destroyed:** An encrypted payload is emptied when its link is revoked or spent, and on the next cron run after it expires. Only the audit row stays for the grace period.
* **Tokens stay out of the site log:** The engine hides the token from its own log entries and from 404 entries. Your web server's access log still records full URLs.
* **Expiry, open limits, revocation:** Arbitrary expiry timestamps (consumers offer their own presets), an optional maximum number of opens (link visits), and idempotent revocation with the audit row retained.
* **Opens are counted safely:** By default each link visit (`s/{token}`) counts as one open. A consumer can count opens itself, when it really shows the content, with `acuity_secure_link_consume()`. The check and the count are one database update, so simultaneous requests cannot go over the limit. Burn-on-read consumers can mark a link **spent** - it stops working and its encrypted payload is destroyed, but the audit row is kept until an administrator deletes it.
* **Admin listing:** Every link with its label, type, payload summary (encrypted payloads shown as encrypted), dates, open count, status, and **Revoke** / **Delete** operations at **Admin → Configuration → Acuity Utils → Secure Links**.
* **Automatic hygiene:** Cron purges links that have been expired or revoked beyond a configurable grace period, invoking consumer cleanup for each.
* **Leak-resistant by default:** Resolution responses send `Referrer-Policy: no-referrer` and `X-Robots-Tag: noindex, nofollow`, and are excluded from the anonymous page cache.
* **Full audit trail:** watchdog entries for create, successful resolve, failed resolve, revoke, delete, and purge.
* **Backdrop Native:** Built exclusively for Backdrop CMS using strict PHP 8.0+ standards and Backdrop APIs throughout.

## Requirements

- Backdrop CMS 1.x
- PHP 8.0+ (While the code may technically function with PHP 7.4 at this time, we strictly require PHP 8.0+ and will not address issues related to older PHP versions.)
- Companion module: [Acuity Encrypt](../acuity_encrypt) (provides the AES-256-GCM primitive for token-derived payload encryption)
- A consumer module that registers at least one link type, e.g. [Acuity Secure Message](../acuity_secure_message)

## Installation

Install this module using the official Backdrop CMS instructions at https://docs.backdropcms.org/documentation/extend-with-modules

Enable the module, then clear your system caches to register the `s/{token}` route.

## Configuration

1. Grant the `create secure links` permission to roles that may create links via consumer modules, and `administer secure links` to administrators. Neither is granted to any role by default.
2. Review the link listing at **Admin → Configuration → Acuity Utils → Secure Links** - links can be revoked here at any time.
3. Optionally adjust `acuity_secure_link.settings` config: `flood_threshold` (default 15 attempts), `flood_window` (default 3600 seconds), and `purge_grace_days` (default 30 - how long expired/revoked links remain visible for auditing before cron removes them).

## Consumer API

```php
// Register a link type:
function mymodule_acuity_secure_link_type_info(): array {
  return [
    'my_type' => [
      'label' => t('My link type'),
      'render callback' => 'mymodule_link_page',   // receives ($link, $payload)
      'file' => 'mymodule.pages.inc',
    ],
  ];
}

// Create → ['id' => int, 'url' => string]; the URL is shown ONCE.
$result = acuity_secure_link_create('my_type', ['nid' => 42], [
  'expires' => REQUEST_TIME + 86400,
  'max_views' => 0,                 // maximum opens (link visits); 0 = unlimited
  'label' => 'Site inspector',
  'encrypt_payload' => FALSE,       // TRUE = token-derived key, server-unreadable
]);

acuity_secure_link_resolve($token);        // validates + counts one open, or FALSE
acuity_secure_link_resolve($token, FALSE); // validates WITHOUT counting an open
acuity_secure_link_consume($link);         // takes one open; FALSE = none left, don't show the content
acuity_secure_link_hide_token();           // call in a render callback: keeps the token out of the log
acuity_secure_link_mark_spent($id);        // burn: stops resolving, audit row kept (shows "Used")
acuity_secure_link_revoke($id);            // audit row remains
acuity_secure_link_delete($id);            // permanent; fires the delete hook
acuity_secure_link_list('my_type');        // for consumer admin pages
```

Consumers can call `acuity_secure_link_resolve()` from their own access checks (for example a private-file download route that accepts either normal node access or a valid unexpired link).

## Issues

Bugs and feature requests should be reported in the Issue Queue: https://github.com/backdrop-contrib/acuity_secure_link/issues

## Security

Reviewed on 1 January 2027 for the kinds of vulnerability reported in the Drupal security advisories of 7 October to 21 December 2026. Those advisories were for Drupal and do not apply to Backdrop directly; this module was checked for the same classes of mistake.

Please report security issues privately to security@backdropcms.org, not in the issue queue.

## Current Maintainer(s)
- Steve Moorhouse (albanycomputers) (https://github.com/albanycomputers)
- Additional maintainers and contributors welcome.

## Planned Features

The following are on the roadmap but not yet implemented:

* **Access-grant consumer verification suite:** A small test consumer proving the grant pattern end-to-end (plain payload, consumer-defined expiry presets, resolve from a file-download access check).
* **Per-consumer flood budgets:** Separate flood event names per link type, so abuse of one consumer's links cannot lock out another's.
* **Creation UI helpers:** Shared form elements (expiry preset radios, label field) consumers can reuse instead of rebuilding.

## Credits
- Steve Moorhouse - Zulip (DrAlbany)
- Current development is sponsored by [Albany Computer Services](https://www.albany-computers.co.uk), providers of computer support, [web design](https://www.albanywebdesign.co.uk), and [web hosting](https://www.albany-hosting.co.uk).

## Notes About Use of AI

This module was developed with significant help from AI tools, which were used to write code, plan features and test. The maintainer directs the work, and reviews the code and tries it on real sites before a full release. Alpha and beta versions are for testing, and may not have been fully reviewed yet.

Please look over the code and tell us about anything odd, or anywhere it doesn't follow Backdrop best practice. Issues and pull requests are welcome.

## License
This project is GPL v2 or later software. See the LICENSE.txt file in this directory for complete text.
