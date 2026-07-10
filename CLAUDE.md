# Acuity Secure Link — Module Notes

**Status: Phase A core + Phase B (acuity_secure_message, incl. encrypted
attachments) BUILT AND TESTED** on the bertie dev site. Original build +
compose-form/email browser tests passed 2026-07-06. **Persistence, opens &
open-limits enhancement added and tested 2026-07-09** (23-assertion CLI
harness: one-time, N-opens, open-limit enforcement, follow-on non-counting,
attachment blob round-trip; live reveal spot-checked). See the 2026-07-09
deviation bullet below and TODO.md.
Testing note: bee does not run natively on Windows — use a CLI PHP script
that bootstraps BACKDROP_BOOTSTRAP_FULL directly instead.

Build deviations from the original spec (the sections below are updated):
- `revoked` is an int **timestamp** (0 = not revoked), not a tinyint —
  cron needs to know *when* a link was revoked to apply the purge grace.
- Flood threshold/window and purge grace are CMI config
  (`acuity_secure_link.settings`: flood_threshold 15, flood_window 3600,
  purge_grace_days 30) rather than hardcoded.
- Resolution endpoint also calls `backdrop_page_is_cacheable(FALSE)` so the
  anonymous page cache can never serve one visitor's resolved content (or
  the 404) to another.
- Admin listing adds an 'exhausted' (open limit reached) status alongside
  active/revoked/expired.
- **2026-07-09 — opens & spent state:** `view_count` is presented as "Opens"
  and means *link visits* only. An open = a **GET** of `s/{token}`; the
  resolution endpoint passes `$count_open = (REQUEST_METHOD === 'GET')`, so a
  form POST back to the same URL (a consumer's two-step reveal) and follow-on
  actions like attachment downloads pass FALSE. When `$count_open` is FALSE,
  `resolve()` skips BOTH the view_count increment AND the `max_views` limit
  check (the follow-on action is part of an already-authorised open) — this is
  what lets a small open limit coexist with the two-request reveal flow.
  Burn-on-read consumers now call `acuity_secure_link_mark_spent()` (new
  `spent` timestamp column, added by `hook_update_1000`) instead of
  `_delete()`: the link stops resolving but its audit row is kept (status
  "Used"), excluded from cron purge, until an admin deletes it via the new
  Delete operation.

## Purpose

Generic tokenised secure-link core for Backdrop. One module owns the full
lifecycle: create link → deliver URL → recipient (no account required) gets
scoped, expiring access → link is revocable and audited.

Consumers register link types via a hook and provide the page that renders
when a valid token is resolved. Two consumer patterns drive the design:

1. **Secret reveal** (`acuity_secure_message`, in this package) — one-time
   secret delivery, e.g. emailing a password. Payload encrypted with a
   token-derived key so the server cannot read it at rest.
2. **Access grants** (site-specific consumer modules, not in this package) —
   guest access to a scoped set of content, e.g. a document portal sharing
   one project's files for 7 days. Payload is a plain grant (the server
   must read it to enforce access).

Rationale: both are the same architecture (token → scoped expiring access →
revoke → audit). Build the core once, maintain one token/expiry/revocation
codebase. This module stays generic — it must not reference any consuming
site or product.

---

## Design decisions (agreed 2026-07-06)

1. **Tokens are never stored raw.** Only `hash('sha256', $token)` is stored.
   The full token exists only in the generated URL — a database dump cannot
   be used to mint working links.
2. **Token format:** `random_bytes(32)` → base64url (43 chars, 256 bits).
3. **Optional token-derived payload encryption.** Key =
   `hash_hkdf('sha256', $token, 32, 'acuity_secure_link')`. Because only the
   token hash is stored, the server cannot decrypt the payload at rest —
   only the holder of the emailed link can. Used by `acuity_secure_message`.
   **NOT used by access-grant consumers** — there the server must read the
   grant (e.g. project/category) to enforce access, so the payload stays
   plain JSON.
4. **Single resolution endpoint** (`s/{token}`) with flood control. Uniform
   404 for unknown, expired, and revoked tokens — no oracle distinguishing
   "never existed" from "expired".
5. **Consumers register via `hook_acuity_secure_link_type_info()`** returning
   type id → render callback, plus optional revoke/expire callbacks.

---

## Schema

Table `acuity_secure_link`:

```
id          serial
type        varchar(64)    consumer type id ('message', 'doc_share', …)
token_hash  char(64)       sha256 hex of raw token — UNIQUE index
payload     text/blob      JSON; token-encrypted for secure_message
label       varchar(255)   recipient name shown in admin ("Council Inspector")
uid         int            creator
created     int            timestamp
expires     int            timestamp, 0 = never
max_views   int            maximum opens (link visits), 0 = unlimited
view_count  int            opens so far (link visits; follow-on actions don't count)
revoked     int            timestamp when revoked, 0 = not revoked
spent       int            timestamp when consumed by a burn-on-read consumer, 0 = not spent
last_access int
```

Token-encrypted payload wire format: `tok:base64(iv[12] . tag[16] . ct)` —
same AES-256-GCM construction as acuity_encrypt but a distinct prefix,
because the key is per-link (HKDF of token), not a site key slot.

---

## Public API

```php
// Create. Returns ['id' => int, 'url' => 'https://…/s/{token}'] — the ONLY
// time the raw token exists. $options: expires (timestamp), max_views,
// label, encrypt_payload (bool — token-derived key).
acuity_secure_link_create(string $type, array $payload, array $options = []);

// Resolve raw token → link record with decoded payload, or FALSE.
// Checks hash match, revoked, spent, expiry, max_views. When $count_open is
// TRUE (default) counts one open (view_count++/last_access); pass FALSE to
// validate/decode without counting (e.g. attachment download after the visit
// was already counted). Caller (menu callback) handles flood control first.
acuity_secure_link_resolve(string $token, bool $count_open = TRUE);

acuity_secure_link_mark_spent(int $id); // burn: stops resolving, audit row kept ("Used"), not cron-purged
acuity_secure_link_revoke(int $id);     // audit row remains
acuity_secure_link_delete(int $id);     // permanent — fires the delete hook
acuity_secure_link_load(int $id);
acuity_secure_link_list(string $type = NULL);  // for admin/consumer listings
```

---

## Resolution endpoint

- Path: `s/%` — access callback TRUE (the token IS the credential).
- Flood control before any DB lookup: `flood_is_allowed()` per IP
  (e.g. 15 attempts/hour), `flood_register_event()` on failed resolve.
- Valid token → dispatch to the consumer's render callback with the link
  record and payload.
- Response pages send `Referrer-Policy: no-referrer` and
  `X-Robots-Tag: noindex` — tokens live in URLs; don't leak them via
  Referer headers or search indexing.
- watchdog() on create, successful resolve, failed resolve, revoke.

---

## Consumer 1: acuity_secure_message (BUILT 2026-07-06 — `../acuity_secure_message/`)

- Compose form at secure-message/new: message body, recipient label, expiry
  presets (1h/24h/7d/30d), access mode (destroy after one reveal / allow N
  opens — maps to one_time / max_views), optional "email this link" via
  `backdrop_mail()` (email carries the link only, never the secret).
- Payload = message body, stored token-encrypted (`encrypt_payload = TRUE`).
- **Two-step reveal** (design decision): the URL renders only a Reveal
  button; the explicit POST shows the message and, for one-time messages,
  destroys the secret (message body is inert once spent; attachment blob is
  removed) and calls `acuity_secure_link_mark_spent()` — the audit row is
  kept ("Used") rather than deleted. Rationale: email security scanners
  prefetch links — a burn-on-GET design would destroy messages before a
  human ever saw them. Consequence: one-time is enforced by mark-spent-on-
  reveal (or on attachment download), NOT max_views (which would break the
  two-request flow); an unrevealed one-time message survives until expiry.
- Uses acuity_encrypt's `acuity_encrypt_encrypt_with_key()` /
  `_decrypt_with_key()` (implemented 2026-07-06) via the core's
  encrypt_payload option.

## Consumer pattern 2: access grants (site-specific, not in this package)

The core must support this shape of consumer without modification. Generic
requirements the core API/endpoint must satisfy:

- Plain-JSON grant payloads readable by the server (e.g.
  `{ project: nid, category: tid|null }`).
- Arbitrary expiry timestamps so consumers can offer presets (24h / 7d /
  30d / custom).
- Consumer render callback receives the resolved link + payload and builds
  its own scoped listing page.
- Consumers can call `acuity_secure_link_resolve()` from their own access
  checks (e.g. a private-file download route that accepts EITHER normal
  node access OR a valid unexpired link covering the file).
- `acuity_secure_link_list($type)` supports consumer-built "active links"
  admin pages: label, scope, created/expires, revoke. Raw URL is shown
  only at creation — it cannot be reconstructed from the stored hash.

---

## Cron

Purge rows past expiry + 30-day grace, and revoked rows older than 30 days.
Grace period keeps the audit trail visible in admin for a while after expiry.
**Spent links are excluded** — a consumed burn-on-read link is kept for audit
until an admin deletes it, however old it is.

Note: cron only *purges* (deletes) dead rows. Expiry itself is enforced
lazily in `resolve()` — a link stops working the instant `REQUEST_TIME`
passes `expires`, on the next visit, regardless of when cron next runs.

---

## Permissions

- `administer secure links` — admin listing, revoke any link.
- `create secure links` — create/revoke own links.
Consumers may layer their own permissions on top.

---

## Security notes

- Lookup is by computed sha256 hash against a unique index — no
  timing-sensitive string comparison in PHP.
- HTTPS assumed everywhere; tokens travel in URLs.
- The token-derived-key pattern means a DB-only compromise exposes neither
  working links (hashes only) nor secure-message plaintext (key material is
  in the token, which isn't stored).
- Expired/revoked/unknown are indistinguishable to the requester.

---

## File map

```
acuity_secure_link.info
acuity_secure_link.module      Public API + hooks (menu, permission, config_info, cron)
acuity_secure_link.install     Schema + CMI config lifecycle
acuity_secure_link.pages.inc   Resolution endpoint + consumer dispatch
acuity_secure_link.admin.inc   Links listing, revoke + delete confirm forms
config/acuity_secure_link.settings.json  flood_threshold / flood_window / purge_grace_days
```

The .inc files contain only page/form callbacks, so they are loaded via
`'file'` keys in hook_menu() rather than unconditionally at boot (unlike
acuity_encrypt, whose .inc files carry hook implementations).
