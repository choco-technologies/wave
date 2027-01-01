# Wave views

The application and every screen variant use the same dmview properties and
events. Two screens are packaged: the Elecrow portrait layout (`views/480x800/`,
the rent of 480 x 700, the default one) and an 800x1280 portrait screen
(`views/800x1280/`, 800 x 1120, e.g. the 8" ESP32-P4 board), which
`scripts/scale_view.py` makes of the 480x800 one - run it after a change of that
page. Add another layout under `views/<screen>/index.html` with its
`index.html.ini`, its `views=` line in `wave.dmr` and the screen ID in
`WAVE_SCREENS`. Each layout compiles as `wave.dmv`. Keep the account
fields and confirmation accessible in the smaller rent used while typing.

PhoneUI owns the screen and supplies the name of the rent. Wave claims it via
`libdmview_claim` and exits when PhoneUI revokes it. Focusing a text field calls
`libdmview_rent_request_text`. Character and key events from the active input
device come through the claim. The view handles `rent.size` via the `compact`
property. The application worker handles the HTTPS calls separately from the
view event loop.

The view emits `page`, `edit`, `sign`, `forget`, `browse`, `track`, `output` and `play`.
The application publishes the current page, text and focus, up to six library
rows, pagination flags, and playback state. Open
`views/480x800/index.html` in a browser to preview the UI with sample data.

The packaged raster fonts are generated from Inter. The icons use Phosphor. Both
font notices live next to their sources in `views/assets/fonts`.
