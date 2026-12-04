/* Browser preview of the dmview properties. The page compiler skips this file. */
(() => {
    const properties = new Map();
    const watchers = new Map();
    const catalog = [
        ['Blue Hours', 'Field Notes'], ['Night Signal', 'Atlas Lines'],
        ['Gold on the Water', 'June Static'], ['Open Window', 'Field Notes'],
        ['Paper Satellites', 'Atlas Lines'], ['Low Tide', 'June Static'],
        ['First Light', 'Field Notes'], ['Distant Coast', 'June Static']
    ];
    let offset = 0;
    let shown = [];
    let focus = 0;
    let selection = -1;
    let playing = false;
    const values = ['', '', 'https://wave.example', 'listener', ''];
    const placeholders = ['', 'Search tracks or artists', 'Server address', 'Username', 'Password'];

    function set(name, value) {
        if (properties.get(name) !== value) {
            properties.set(name, value);
            (watchers.get(name) || []).forEach(callback => callback());
        }
    }

    function library() {
        const matches = catalog.filter(row => row.join(' ').toLowerCase().includes(values[1].toLowerCase()));
        shown = matches.slice(offset, offset + 6);
        for (let i = 0; i < 6; i++) {
            set('row.' + i + '.visible', Number(i < shown.length));
            if (i < shown.length) {
                set('row.' + i + '.title', shown[i][0]);
                set('row.' + i + '.artist', shown[i][1]);
            }
        }
        set('pagination', Number(offset > 0) + 2 * Number(offset + 6 < matches.length));
        set('status', matches.length ? (offset + 1) + '–' + (offset + shown.length) + ' of ' + matches.length + ' tracks' : 'No matching tracks');
    }

    function playback() {
        const track = catalog[selection];
        set('now.title', track ? track[0] : 'Select a track');
        set('now.artist', track ? track[1] : '');
        set('play.label', playing ? 'Pause' : 'Play');
        set('play.active', Number(playing));
        set('player.status', 'Preview output');
    }

    function typed() {
        for (let i = 1; i < values.length; i++) {
            const value = i === 4 ? '*'.repeat(values[i].length) : values[i];
            set(['', 'query', 'server', 'user', 'password'][i], value || (i === focus ? '' : placeholders[i]));
        }
        set('focus', focus);
    }

    window.dmod = {
        prop(name, initial) { if (!properties.has(name)) properties.set(name, initial); },
        get(name) { return properties.get(name); },
        set,
        onchange(name, callback) {
            if (!watchers.has(name)) watchers.set(name, []);
            watchers.get(name).push(callback);
        },
        emit(name, value) {
            if (name === 'page') {
                focus = 0;
                typed();
                set('page', value);
            } else if (name === 'edit') {
                focus = focus === value ? 0 : value;
                typed();
            } else if (name === 'browse') {
                offset = Math.max(0, offset + value * 6);
                library();
            } else if (name === 'track' && shown[value]) {
                selection = catalog.indexOf(shown[value]);
                playing = true;
                playback();
                set('page', 1);
            } else if (name === 'play' && selection >= 0) {
                if (value) selection = (selection + value + catalog.length) % catalog.length;
                else playing = !playing;
                playback();
            } else if (name === 'sign') {
                focus = 0;
                values[4] = '';
                typed();
                set('page', 0);
            } else if (name === 'forget') {
                set('account.saved', 0);
                set('account.status', 'Saved password removed');
            } else if (name === 'output') playback();
        }
    };
    document.addEventListener('keydown', event => {
        if (!focus || event.ctrlKey || event.altKey || event.metaKey) return;
        const field = focus;
        if (event.key === 'Enter' || event.key === 'Escape') focus = 0;
        else if (event.key === 'Backspace') values[field] = Array.from(values[field]).slice(0, -1).join('');
        else if (Array.from(event.key).length === 1) values[field] += event.key;
        else return;
        event.preventDefault();
        typed();
        if (field === 1) {
            offset = 0;
            library();
        }
    });
    document.addEventListener('DOMContentLoaded', () => {
        typed();
        library();
        playback();
        set('account.status', 'Browser preview');
    });
})();
