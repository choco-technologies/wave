# Wave views

The application and every screen variant use the same dmview properties and
events. The only packaged screen is the Elecrow portrait layout. Add another
layout under `views/<screen>/index.html` with its `index.html.ini` and add the
screen ID to `WAVE_SCREENS`. Each layout compiles as `wave.dmv`. Keep the account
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
