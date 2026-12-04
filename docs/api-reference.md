# Application arguments

```sh
wave [--display NAME] [--view PATH] [--ca PATH]
```

PhoneUI passes `--display` with the name of its rent. When launched from the
shell without it, Wave takes the first registered display. It uses
`/ext/views/wave/wave.dmv` when present and falls back to
`/eviews/wave/wave.dmv`. Supply `--view` to choose another compiled view.

For HTTPS, `--ca` overrides `/ext/cfg/wave/ca.pem`. An HTTP-only build accepts an
explicit `http://` address and reports HTTPS as unavailable.
