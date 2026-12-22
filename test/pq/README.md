# Post-quantum nkeys fixtures

Used by `test_PQConnect`, which needs nats-server 2.15.4 or later and a client built with
post-quantum support (TLS and OpenSSL 3.5 or later); it skips otherwise. Tests run from
`test/`, so it opens these files as `pq/...`. Generated once with nkeys v0.5.1 and jwt v2.9.1;
the JWTs do not expire, except for `user-mldsa65-expired.creds`, which is expired on purpose.

- `operator.conf`: an ML-DSA-65 operator and account, preloaded with `resolver: MEMORY`.
  The users in `user-*.creds` belong to that account.
- `nkey.conf`: nkey-only users, listed by their full public keys. Their seeds are in
  `user-*.nk`.

Servers built with jwt v2.9.0 cannot verify these JWTs.
