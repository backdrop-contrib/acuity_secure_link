# Changelog

## 1.x-0.6.1 (2027-01-01)

- No code changes. README updated; version matches Secure Message 1.x-0.6.1.

## 1.x-0.6.0 (2027-01-01)

- Security hardening.
- Link tokens no longer appear in the site log; update 1001 removes old ones.
- Encrypted payloads are destroyed when a link is revoked, spent or expired.
- Opens are checked and counted in one step.
- New: acuity_secure_link_consume(), _replace_payload(), _wipe(), _hide_token(), hook_acuity_secure_link_wipe() and the 'consumer counts opens' type option.
- Token pages are sent with no-store.

## 1.x-0.5.0 (2026-07-10)

- First beta release.
