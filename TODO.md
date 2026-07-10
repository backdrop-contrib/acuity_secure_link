# Acuity Secure Link — TODO

Design agreed 2026-07-06 — full spec in CLAUDE.md. Items in **bold** are
blockers for the first working version.

---

## Phase A — Core (built 2026-07-06, in-Backdrop testing outstanding)

- [x] **Scaffold module** (.info, .module, .install with schema from CLAUDE.md)
- [x] **Token create/resolve API**
      - `acuity_secure_link_create()` — random_bytes(32) → base64url URL,
        store sha256 hash only
      - `acuity_secure_link_resolve()` — hash lookup, revoked/expiry/max_views
        checks, view_count + last_access update
      - `acuity_secure_link_revoke()` / `_load()` / `_list()`
- [x] **Resolution endpoint `s/%`**
      - flood_is_allowed / flood_register_event per IP before DB lookup
      - uniform 404 for unknown/expired/revoked
      - Referrer-Policy: no-referrer + X-Robots-Tag: noindex headers,
        plus backdrop_page_is_cacheable(FALSE)
      - dispatch to consumer via hook_acuity_secure_link_type_info()
- [x] **Token-derived payload encryption** (`tok:` wire format, hash_hkdf
      key) — uses new `acuity_encrypt_encrypt_with_key()` /
      `_decrypt_with_key()` (implemented in acuity_encrypt same day)
- [x] **Admin listing + revoke** (`administer secure links` /
      `create secure links` permissions)
- [x] Cron purge: expired/revoked past configurable grace (default 30 days)
- [x] watchdog logging: create / resolve ok / resolve fail / revoke / purge

Standalone crypto tests passed 2026-07-06 (token shape, HKDF determinism,
GCM round trip, wrong-key/tamper rejection, fresh IV, key-length guards,
`tok:` wire format). Everything below needs a live Backdrop install.

## Phase A testing — ALL PASSED 2026-07-06

Run via CLI bootstrap harness (31 assertions) + HTTPS checks against
bertie.test. bee is not needed on Windows — a plain PHP script that
bootstraps BACKDROP_BOOTSTRAP_FULL does the same job natively.

- [x] Create → resolve round trip; view_count increments; last_access set
- [x] Expired link → 404; revoked link → 404; unknown token → 404;
      malformed token → 404 (verified indistinguishable over HTTPS)
- [x] max_views enforced; over-limit link rejected
- [x] Flood: 15 bad tokens from one IP → lockout (even valid links 404
      during lockout; recovery confirmed after flood rows cleared)
- [x] DB check: raw token nowhere in row; token-encrypted payload has
      `tok:` prefix, no plaintext fragments
- [x] Cron purges past-grace rows, keeps inside-grace rows
- [x] Endpoint headers verified: Referrer-Policy: no-referrer,
      X-Robots-Tag: noindex, Cache-Control: no-cache
- [x] watchdog audit entries written (create/resolve/fail/revoke/flood)

## Phase B — acuity_secure_message consumer (built 2026-07-06, untested)

- [x] Compose form (body, recipient label, expiry presets, one-time flag)
      at secure-message/new (`create secure links` permission)
- [x] Payload token-encrypted (`encrypt_payload`); link URL shown once
- [x] Optional backdrop_mail() delivery — email carries the link only,
      never the secret
- [x] Two-step reveal: URL shows a Reveal button; only the explicit click
      shows the message and (for one-time) DELETES the link via new core
      `acuity_secure_link_delete()`. GET-prefetching email scanners cannot
      burn a one-time message.

## Phase B testing (mostly passed 2026-07-06)

- [x] Reveal flow end-to-end in browser (Steve): one-time message created
      via API → Reveal button → body matches incl. multiline + unicode
- [x] One-time: row deleted from DB on reveal; URL 404s afterwards
- [x] Non-one-time: repeat GETs return 200
- [x] GET the URL twice without clicking Reveal → message NOT burned;
      pre-reveal page does NOT contain the secret
- [x] DB check: payload has `tok:` prefix, no plaintext body anywhere
- [x] Compose form at secure-message/new: browser test passed (Steve,
      2026-07-06)
- [x] Email delivery tested OK (Steve, 2026-07-06) — Phase B complete

## Phase B follow-on — encrypted file attachments (design agreed 2026-07-06)

Send a document (Word/PDF) via a secure message instead of emailing it.
Much simpler than general file-at-rest encryption (acuity_encrypt Phase 3):
no derivatives, no third-party readers, no rotation — and STRONGER at rest,
because the attachment uses the same HKDF(token)-derived key as the body,
so the server cannot decrypt what it stores.

BUILT + TESTED 2026-07-06 (15-assertion CLI + HTTPS download/burn flow):

- [x] Compose form: optional upload (20MB cap, extension whitelist;
      whole-file GCM in memory, raw iv.tag.ct binary on disk); plaintext
      temp upload deleted immediately after encryption; link deleted if
      blob storage fails (no orphaned half-messages)
- [x] Ciphertext stored as anonymous blob `private://secure_message/{id}.bin`;
      original filename/mime/size live INSIDE the token-encrypted payload —
      verified: neither filename nor content readable on disk or in DB
- [x] Reveal page: message body + download link; download route
      (secure-message/dl/{token}) resolves the token again and streams the
      decrypted file under its real name (sanitized headers, nosniff,
      shared flood budget with s/{token})
- [x] One-time semantics: WITH attachment the first successful DOWNLOAD is
      the burn event (verified: reveal survives, second download 404s,
      blob gone); without attachment, burn-on-reveal as before
- [x] Cleanup via new core hook_acuity_secure_link_delete(): blob removed
      on burn, manual delete, AND cron purge (all three verified)
- [x] Email wording mentions an attachment exists, never its name

Outstanding (browser):
- [ ] Compose with attachment via the form UI (validates extension/size,
      link shown once, full send→reveal→download round trip)

## Enhancement — persistence, opens & open-limits (2026-07-09)

Reworked so consumed burn-on-read links stay auditable, and "opens" became a
meaningful count. BUILT + TESTED 2026-07-09 (23-assertion CLI harness:
one-time, N-opens, open-limit enforcement, follow-on non-counting, attachment
blob round-trip — all pass; live reveal flow spot-checked by Steve).

- [x] `spent` timestamp column + `hook_update_1000`; `resolve()` treats spent
      links as invalid (uniform 404 alongside revoked/expired)
- [x] `acuity_secure_link_mark_spent()` — burn-on-read now KEEPS the audit row
      (status "Used") instead of deleting it; excluded from cron purge, so it
      persists until an admin deletes it
- [x] Admin listing: **Delete** operation + confirm form (all rows); Revoke
      kept for active links; the "Views" column is now **Opens**
- [x] Opens = link VISITS only: `resolve($token, $count_open = TRUE)`; the
      endpoint counts on GET only, so the two-step reveal POST and attachment
      download don't inflate the count. When `$count_open` is FALSE the
      max_views check is also skipped, so a small open limit still allows the
      reveal/download of an already-counted open (fixes the old "max_views
      breaks the two-request flow" limitation)
- [x] Compose form (acuity_secure_message): "Destroy after one reveal" vs
      "Allow a set number of opens" (maps to one_time / max_views); the
      secret is destroyed on the final allowed open, audit row kept as "Used"
- [x] Menu link for secure-message/new under Admin → Acuity Utils
- [x] Browser: live one-time link shows Opens = 1 (not 2) after Reveal
      (Steve, 2026-07-09)

Security follow-up (2026-07-09, tested): attachments are **single-download** —
the download route destroys the encrypted blob after the first successful
download regardless of remaining opens, so a token holder cannot pull the file
repeatedly (a multi-open link's body stays readable; only the file endpoint
404s once the blob is gone). The link is marked spent only when the open also
exhausts it. Compose form, reveal page, and delivery email all state the file
is single-download. Covered by the 29-assertion harness (test 5).

## Phase C — Access-grant consumer support verification

Site-specific consumers live in their own sites/modules — nothing
product-specific is built here. Before calling the core done, verify it
supports the access-grant consumer pattern end-to-end (see CLAUDE.md
"Consumer pattern 2") with a small test consumer:

- [ ] Plain-JSON grant payload round-trips through create/resolve
- [ ] Arbitrary expiry timestamps work (consumer-defined presets)
- [ ] Consumer render callback receives link record + payload
- [ ] `acuity_secure_link_resolve()` callable from a consumer's own access
      check (e.g. a file download route) without side effects beyond
      view_count/last_access
- [ ] `acuity_secure_link_list($type)` returns what an "active links"
      admin page needs: label, scope payload, dates, revoked state
