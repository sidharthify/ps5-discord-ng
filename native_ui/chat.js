/* Discord text chat inside Game Base, injected into NPXS40036
 * (rnps-action-cards) next to PRELUDE_AC. It wraps the DiscordInfoScreen
 * route, the page of one voice channel or DM, and finds everything by name so
 * it doesn't depend on a bundle's module numbers. */
(function () {
  if (globalThis.__dngChat) return;
  globalThis.__dngChat = 1;

  const API = 'http://127.0.0.1:8099/api/chat/';
  const HEADERS = {'X-DNG-Action': 'chat'};
  const POLL_MS = 1500;
  const MAX_LENGTH = 2000;

  /* Calls visit with each loaded module's exports and their default export. */
  function eachExport(req, visit) {
    Object.keys(req.c).forEach((id) => {
      const exports = req.c[id] && req.c[id].exports;
      if (!exports || typeof exports !== 'object') return;
      visit(exports);
      if (exports.default && typeof exports.default === 'object') visit(exports.default);
    });
  }

  function findExport(req, test) {
    let found = null;
    eachExport(req, (e) => {
      if (!found && test(e)) found = e;
    });
    return found;
  }

  function request(path, options) {
    return fetch(API + path, Object.assign({headers: HEADERS}, options))
      .then((r) => r.json())
      .then((j) => {
        if (!j.ok) throw new Error(j.error);
        return j;
      });
  }

  function errorText(e) {
    return (e && e.message) || 'Something went wrong. Try again.';
  }

  function channelRows(guild) {
    const rows = [{kind: 'link', title: 'All servers and messages', view: {name: 'servers'}}];
    let category = '';
    guild.channels.forEach((c) => {
      if (c.category !== category) {
        category = c.category;
        rows.push({kind: 'header', title: category});
      }
      const view = {name: 'chat', id: c.id, title: '# ' + c.name, readOnly: !c.can_send, guildId: guild.id};
      rows.push({kind: 'link', title: view.title, view});
    });
    return rows;
  }

  function serverRows(data) {
    const sections = [
      ['Direct messages', data.dms.map((d) => ({name: 'chat', id: d.id, title: d.name}))],
      ['Servers', data.guilds.map((g) => ({name: 'channels', guildId: g.id, title: g.name}))],
    ];
    return sections.filter((s) => s[1].length).reduce((rows, s) => rows.concat(
      {kind: 'header', title: s[0]}, s[1].map((view) => ({kind: 'link', title: view.title, view}))), []);
  }

  function clock(iso) {
    const d = new Date(iso);
    const pad = (n) => (n < 10 ? '0' : '') + n;
    return isNaN(d) ? '' : pad(d.getHours()) + ':' + pad(d.getMinutes());
  }

  function buildScreen(req, Original) {
    const R = findExport(req, (e) => typeof e.useState === 'function' && typeof e.useEffect === 'function');
    const J = findExport(req, (e) => typeof e.jsx === 'function' && typeof e.jsxs === 'function');
    const RN = req(0);
    const parts = ['View', 'Text', 'Image', 'Button', 'TextInput', 'ListViewPS', 'FocusLayerPS', 'ActivityIndicator', 'Modal'];
    if (!R || !J || !RN || !parts.every((p) => RN[p])) return Original;

    const sizes = RN.FontSizePS || {};
    const S = {
      fill: {flex: 1},
      page: {flex: 1, width: 652, paddingTop: 32},
      title: {marginHorizontal: 32, marginBottom: 16},
      list: {flex: 1, width: 636, alignSelf: 'center'},
      header: {marginLeft: 24, marginTop: 24, marginBottom: 8, opacity: 0.7, fontSize: sizes.SizeXSmall},
      link: {paddingHorizontal: 24, paddingVertical: 20},
      message: {flexDirection: 'row', paddingHorizontal: 24, paddingVertical: 12},
      avatar: {width: 40, height: 40, borderRadius: 20, marginRight: 16, backgroundColor: 'rgba(255,255,255,0.15)'},
      small: {opacity: 0.7, fontSize: sizes.SizeXSmall},
      media: {marginTop: 8, alignSelf: 'flex-start'},
      rounded: {borderRadius: 8},
      viewer: {width: 1920, height: 1080, alignItems: 'center', justifyContent: 'center', backgroundColor: '#000'},
      center: {flex: 1, alignItems: 'center', justifyContent: 'center', paddingHorizontal: 56},
      button: {width: 416, alignSelf: 'center', marginTop: 24, marginBottom: 32},
      footer: {marginHorizontal: 24, marginVertical: 16},
      input: {width: 604, minHeight: 72},
    };

    const h = (type, props, key) => (Array.isArray(props.children) ? J.jsxs : J.jsx)(type, props, key);
    const text = (children, style, lines) => h(RN.Text, {children, style, numberOfLines: lines});

    function useLatest(value) {
      const ref = R.useRef(value);
      ref.current = value;
      return ref;
    }

    function List(props) {
      const list = R.useRef(null);
      const source = R.useRef(null);
      if (!source.current) source.current = new RN.ListViewPS.DataSource({rowHasChanged: (a, b) => a !== b});
      const data = R.useMemo(() => {
        source.current = source.current.cloneWithRows(props.rows);
        return source.current;
      }, [props.rows]);
      R.useEffect(() => {
        if (props.startAtEnd && list.current && list.current.setFocusIndex)
          list.current.setFocusIndex({index: props.rows.length - 1, animated: false, forceSetFocus: false});
      }, [props.startAtEnd && props.rows[props.rows.length - 1].id]);
      return h(RN.ListViewPS, {
        ref: list, name: props.name, style: S.list, dataSource: data, renderRow: props.renderRow,
        rowItemFocusable: false, showSeparator: false, edgeFading: true, bottomMarginUnderBottomItem: 16,
      });
    }

    function Loading() {
      return h(RN.View, {style: S.center, children: h(RN.ActivityIndicator, {layout: 'horizontal'})});
    }

    function Notice(props) {
      return h(RN.View, {style: S.center, children: [
        h(RN.Text, {children: props.message}, 'message'),
        props.onRetry && h(RN.Button, {title: 'Try again', style: S.button, onPress: props.onRetry}, 'retry'),
      ]});
    }

    function Page(props) {
      return h(RN.FocusLayerPS, {
        name: 'dng-chat', style: S.page, focusInBehavior: {type: 'lastFocusedItem'}, onBackKeyDown: props.onBack,
        children: [h(RN.View, {style: S.title, children: text(props.title, null, 1)}, 'title')].concat(props.children),
      });
    }

    function Channels(props) {
      const [data, setData] = R.useState(null);
      const [error, setError] = R.useState('');
      const load = () => {
        setError('');
        request('channels').then(setData, (e) => setError(errorText(e)));
      };
      R.useEffect(load, []);

      const guild = data && props.view.name === 'channels' && data.guilds.find((g) => g.id === props.view.guildId);
      const rows = R.useMemo(() => (guild ? channelRows(guild) : data ? serverRows(data) : []), [data, guild]);
      const renderRow = (row) => (row.kind === 'header'
        ? text(row.title, S.header, 1)
        : h(RN.View, {
          focusable: true, style: S.link, accessibilityLabel: row.title,
          onPress: () => props.open(row.view), children: text(row.title, null, 1),
        }));

      let body = h(List, {name: 'dng-channels', rows, renderRow}, 'list');
      if (error) body = h(Notice, {message: error, onRetry: load}, 'error');
      else if (!data) body = h(Loading, {}, 'loading');
      else if (!rows.length) body = h(Notice, {message: 'No text channels or messages yet.', onRetry: load}, 'empty');
      return h(Page, {title: guild ? guild.name : 'Discord', onBack: props.onBack, children: [body]});
    }

    function Media(props) {
      const m = props.media;
      if (!m.thumb) return text(m.name, S.small, 1);
      const size = {width: m.thumb.w * 0.8, height: m.thumb.h * 0.8};
      return h(RN.View, {
        focusable: !!m.full, style: S.media, accessibilityLabel: m.name, onPress: m.full && props.onOpen,
        children: [
          h(RN.Image, {source: {uri: m.thumb.url}, style: [S.rounded, size]}, 'image'),
          m.kind === 'video' && h(RN.Text, {children: 'Video', style: S.small}, 'label'),
        ],
      });
    }

    function Viewer(props) {
      const {url, w, h: height} = props.image;
      return h(RN.Modal, {visible: true, onRequestClose: props.onClose, children: h(RN.FocusLayerPS, {
        name: 'dng-viewer', style: S.viewer, onBackKeyDown: props.onClose,
        children: h(RN.View, {
          focusable: true, accessibilityLabel: 'Close image', onPress: props.onClose,
          children: h(RN.Image, {source: {uri: url}, style: {width: w, height}, resizeMode: 'contain'}),
        }),
      })});
    }

    function Message(props) {
      const m = props.message;
      const label = m.author + ' · ' + clock(m.time) + (props.replying ? ' · replying' : '');
      return h(RN.View, {
        style: S.message,
        children: [
          m.avatar
            ? h(RN.Image, {source: {uri: m.avatar}, style: S.avatar}, 'avatar')
            : h(RN.View, {style: S.avatar}, 'avatar'),
          h(RN.View, {style: S.fill, children: [
            h(RN.View, {
              focusable: true, accessibilityLabel: m.author + ', ' + m.text, onPress: props.onPress,
              children: [
                h(RN.Text, {children: label, style: S.small, numberOfLines: 1}, 'author'),
                m.text !== '' && h(RN.Text, {children: m.text}, 'text'),
              ],
            }, 'message'),
          ].concat(m.media.map((media, i) => h(Media, {media, onOpen: () => props.onOpen(media.full)}, 'media' + i)))}, 'body'),
        ],
      });
    }

    function Composer(props) {
      const [value, setValue] = R.useState('');
      const [status, setStatus] = R.useState('');
      const busy = R.useRef(false);
      const latest = useLatest(value);
      const send = () => {
        const body = latest.current.trim();
        if (!body || busy.current) return;
        busy.current = true;
        setStatus('Sending…');
        const reply = props.replyTo ? '&reply=' + props.replyTo.id : '';
        request('send?channel=' + props.channel + reply, {
          method: 'POST', body, headers: Object.assign({'Content-Type': 'text/plain; charset=utf-8'}, HEADERS),
        }).then(() => {
          setValue('');
          setStatus('');
          props.onSent();
        }, (e) => setStatus(errorText(e))).then(() => {
          busy.current = false;
        });
      };
      const placeholder = props.replyTo ? 'Reply to ' + props.replyTo.author : 'Message ' + props.title;
      return h(RN.View, {style: S.footer, children: [
        h(RN.TextInput, {
          name: 'dng-chat-input', style: S.input, value, placeholder, accessibilityLabel: placeholder,
          maxLength: MAX_LENGTH, returnKeyType: 'send', enableInputUnicodeEmoji: true,
          onChangeText: (t) => {
            latest.current = t;
            setValue(t);
          },
          onSubmitEditing: send,
        }, 'input'),
        status !== '' && h(RN.Text, {children: status, style: S.small}, 'status'),
      ]});
    }

    function Chat(props) {
      const {id, title, readOnly} = props.view;
      const [messages, setMessages] = R.useState(null);
      const [error, setError] = R.useState('');
      const [replyTo, setReplyTo] = R.useState(null);
      const [image, setImage] = R.useState(null);
      const refresh = R.useRef(null);
      R.useEffect(() => {
        let alive = true;
        let last = '';
        let busy = false;
        refresh.current = () => {
          if (busy) return;
          busy = true;
          request('messages?channel=' + id).then((j) => {
            const now = JSON.stringify(j.messages);
            if (!alive) return;
            setError('');
            if (now !== last) setMessages(j.messages);
            last = now;
          }).catch((e) => {
            if (alive) setError(errorText(e));
          }).then(() => {
            busy = false;
          });
        };
        refresh.current();
        const timer = setInterval(refresh.current, POLL_MS);
        return () => {
          alive = false;
          clearInterval(timer);
        };
      }, [id]);

      const replyId = replyTo && replyTo.id;
      const rows = R.useMemo(() => (messages || []).map((m) => (
        {id: m.id, message: m, replying: m.id === replyId})), [messages, replyId]);
      const renderRow = (row) => h(Message, {
        message: row.message, replying: row.replying, onOpen: setImage,
        onPress: () => !readOnly && setReplyTo(row.replying ? null : row.message),
      });

      let body = h(List, {name: 'dng-messages', rows, renderRow, startAtEnd: true}, 'list');
      if (!messages) body = error ? h(Notice, {message: error}, 'error') : h(Loading, {}, 'loading');
      else if (!rows.length) body = h(Notice, {message: 'No messages here yet.'}, 'empty');
      const footer = readOnly
        ? h(RN.View, {style: S.footer, children: text('You can\'t send messages in this channel.', S.small)}, 'footer')
        : h(Composer, {
          channel: id, title, replyTo,
          onSent: () => {
            setReplyTo(null);
            refresh.current();
          },
        }, 'footer');
      const viewer = image && h(Viewer, {image, onClose: () => setImage(null)}, 'viewer');
      return h(Page, {title, onBack: props.onBack, children: [body, footer, viewer]});
    }

    /* The stack is the path of views opened from Sony's page, which stays at
     * the bottom of it. */
    function Screen(props) {
      const [stack, setStack] = R.useState([]);
      const view = stack[stack.length - 1];
      const open = (next) => setStack((s) => s.concat(next));
      const back = (event) => {
        if (!event || !event.repeat) setStack((s) => s.slice(0, -1));
      };
      if (view) return h(view.name === 'chat' ? Chat : Channels, {view, open, onBack: back}, view.name + (view.id || view.guildId));

      const body = (props.data && props.data.body) || {};
      const guildId = body.guildInfo ? body.guildInfo.guildId : body.guildId;
      const channelId = body.channelInfo ? body.channelInfo.channelId : body.channelId;
      const target = guildId ? {name: 'channels', guildId} : {name: 'chat', id: channelId, title: 'Direct message'};
      return h(RN.View, {style: S.fill, children: [
        h(RN.View, {style: S.fill, children: h(Original, props)}, 'original'),
        h(RN.Button, {
          title: guildId ? 'Text channels' : 'Messages', style: S.button, testID: 'dng-chat-open',
          onPress: () => open(target),
        }, 'open'),
      ]});
    }
    return Object.assign(Screen, {navigationOptions: Original.navigationOptions});
  }

  function wrapRoute(req, routes) {
    const route = routes && routes.DiscordInfoScreen;
    if (!route || !route.getScreen || route.dng) return;
    const getScreen = route.getScreen;
    let screen = null;
    route.dng = true;
    route.getScreen = () => {
      if (!screen) screen = buildScreen(req, getScreen());
      return screen;
    };
  }

  /* The card is loaded the first time it opens, so wrap its loader. If it is
   * already loaded, wrap the routes directly. */
  function hookCards(req) {
    const routes = findExport(req, (e) => e.DiscordInfoScreen && e.DiscordInfoScreen.getScreen);
    const cards = findExport(req, (e) => e.ActionCardDiscordInfo && e.ActionCardDiscordInfo.load);
    wrapRoute(req, routes);
    if (!cards) return false;
    const card = cards.ActionCardDiscordInfo;
    const load = card.load;
    card.load = () => {
      const loaded = load();
      wrapRoute(req, loaded.default);
      return loaded;
    };
    return true;
  }

  /* webpack starts each module with factory.call(exports, module, exports,
   * require), so the first such call hands us the bundle's require. The shared
   * library's own loader runs before base_dll is set and is skipped. */
  const call = Function.prototype.call;
  Function.prototype.call = function (self, ...args) {
    const req = args[2];
    if (args.length === 3 && globalThis.base_dll && typeof req === 'function' && req.c && req.m) {
      Function.prototype.call = call;
      const timer = setInterval(() => {
        if (hookCards(req)) clearInterval(timer);
      }, 500);
    }
    return Reflect.apply(this, self, args);
  };
})();
