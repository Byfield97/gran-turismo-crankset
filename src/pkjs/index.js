// Gran Turismo Crankset — PebbleKit JS
// Weather + sunrise/sunset from the Pebble app's built-in weather plugin,
// with offline NOAA solar calculation from saved weather location coordinates
// (or geolocation fallback) when the plugin does not emit sunrise/sunset.
// Lightweight inline HTML configuration page (no external framework).

var SETTINGS_KEY = 'gt_crankset_settings_v1';
var SUN_CACHE_KEY = 'gt_crankset_sun_cache';

var DEFAULTS = {
  themeMode: 0,      // 0=Auto (sunrise/sunset), 1=Always light, 2=Always dark
  showDate: true,
  showWeather: true,
  flickMode: 1       // 0=Off, 1=Battery & Steps, 2=Battery only, 3=Steps only
};

var latestWeather = null;   // { TEMPERATURE?, CONDITIONS? }
var latestSun = null;       // { SUNRISE, SUNSET }
var hasPluginSun = false;
var savedCoords = null;     // { lat, lon }
var sunComputedDay = null;
var geoRequested = false;

function todayKey() {
  var d = new Date();
  return d.getFullYear() + '-' + (d.getMonth() + 1) + '-' + d.getDate();
}

function sendLatest() {
  var payload = {};
  var k;
  if (latestWeather) {
    for (k in latestWeather) {
      if (Object.prototype.hasOwnProperty.call(latestWeather, k)) {
        payload[k] = latestWeather[k];
      }
    }
  }
  if (latestSun) {
    for (k in latestSun) {
      if (Object.prototype.hasOwnProperty.call(latestSun, k)) {
        payload[k] = latestSun[k];
      }
    }
  }
  if (Object.keys(payload).length === 0) return;
  console.log('Sending to watch: ' + JSON.stringify(payload));
  Pebble.sendAppMessage(payload,
    function() { console.log('Weather/sun sent to watch'); },
    function(e) { console.log('Weather/sun send failed: ' + JSON.stringify(e)); });
}

function extractTemperature(prop) {
  if (!prop) return null;
  var val = null;
  var unit = '';
  if (prop.numericValue && prop.numericValue.value !== undefined) {
    val = Number(prop.numericValue.value);
    unit = String(prop.numericValue.unit || '').toUpperCase();
  } else if (prop.shortText && prop.shortText.text) {
    var m = String(prop.shortText.text).match(/-?\d+(\.\d+)?/);
    if (m) val = parseFloat(m[0]);
    unit = String(prop.shortText.text).toUpperCase();
  }
  if (val === null || isNaN(val)) return null;
  if (unit.indexOf('K') !== -1) {
    val = val - 273.15;
  }
  return Math.round(val);
}

var CANONICAL_CONDITIONS = {
  sun: true,
  partly_cloudy: true,
  cloudy: true,
  light_rain: true,
  heavy_rain: true,
  light_snow: true,
  heavy_snow: true,
  rain_and_snow: true,
  storm: true,
  unknown: true
};

function mapConditionString(raw) {
  if (!raw) return null;
  var c = String(raw).toLowerCase().trim();
  if (!c) return null;
  if (CANONICAL_CONDITIONS[c]) return c;
  if (c.indexOf('rain') !== -1 && c.indexOf('snow') !== -1) return 'rain_and_snow';
  if (c.indexOf('storm') !== -1 || c.indexOf('thunder') !== -1 || c.indexOf('lightning') !== -1) {
    return 'storm';
  }
  if (c.indexOf('snow') !== -1 || c.indexOf('sleet') !== -1 || c.indexOf('ice') !== -1 ||
      c.indexOf('blizzard') !== -1 || c.indexOf('flurr') !== -1) {
    return 'light_snow';
  }
  if (c.indexOf('rain') !== -1 || c.indexOf('shower') !== -1 || c.indexOf('drizzle') !== -1) {
    return 'light_rain';
  }
  if (c.indexOf('partly') !== -1 || c.indexOf('few') !== -1 || c.indexOf('scattered') !== -1) {
    return 'partly_cloudy';
  }
  if (c.indexOf('cloud') !== -1 || c.indexOf('overcast') !== -1 || c.indexOf('fog') !== -1 ||
      c.indexOf('mist') !== -1 || c.indexOf('haze') !== -1 || c.indexOf('wind') !== -1) {
    return 'cloudy';
  }
  if (c.indexOf('sun') !== -1 || c.indexOf('clear') !== -1 || c.indexOf('fair') !== -1) {
    return 'sun';
  }
  return 'unknown';
}

function readTextProp(prop) {
  if (!prop) return '';
  if (typeof prop === 'string') return prop;
  if (prop.longText && prop.longText.text) return String(prop.longText.text);
  if (prop.shortText && prop.shortText.text) return String(prop.shortText.text);
  if (prop.text) return String(prop.text);
  return '';
}

function extractConditionCode(props) {
  if (!props) return null;
  var code = mapConditionString(readTextProp(props.condition_code));
  if (code && code !== 'unknown') return code;
  if (props.condition) {
    var fallbackRaw = '';
    if (typeof props.condition === 'string') {
      fallbackRaw = props.condition;
    } else if (props.condition.shortText && props.condition.shortText.text) {
      fallbackRaw = String(props.condition.shortText.text);
    } else if (props.condition.longText && props.condition.longText.text) {
      fallbackRaw = String(props.condition.longText.text);
    }
    var mapped = mapConditionString(fallbackRaw);
    if (mapped) return mapped;
  }
  return code;
}

function parseSunMinutes(prop) {
  if (prop === null || prop === undefined) return null;
  var num = null;
  var str = null;

  if (typeof prop === 'number') {
    num = prop;
  } else if (typeof prop === 'string') {
    str = prop;
  } else if (typeof prop === 'object') {
    if (prop.timestamp && typeof prop.timestamp === 'object' && prop.timestamp.value !== undefined) {
      num = Number(prop.timestamp.value);
    } else if (prop.timestamp !== undefined) {
      num = Number(prop.timestamp);
    } else if (prop.numericValue && prop.numericValue.value !== undefined) {
      num = Number(prop.numericValue.value);
    } else if (prop.shortText && prop.shortText.text) {
      str = String(prop.shortText.text);
    } else if (prop.longText && prop.longText.text) {
      str = String(prop.longText.text);
    } else if (prop.text) {
      str = String(prop.text);
    } else if (prop.value !== undefined) {
      if (typeof prop.value === 'number') num = prop.value;
      else str = String(prop.value);
    }
  }

  if (num !== null && !isNaN(num) && num > 0) {
    var ms = (num < 1e11) ? (num * 1000) : num;
    var dt = new Date(ms);
    if (!isNaN(dt.getTime())) {
      return dt.getHours() * 60 + dt.getMinutes();
    }
  }

  if (str) {
    var parsed = Date.parse(str);
    if (!isNaN(parsed)) {
      var d2 = new Date(parsed);
      return d2.getHours() * 60 + d2.getMinutes();
    }
    var m = str.match(/(\d{1,2}):(\d{2})\s*(am|pm)?/i);
    if (m) {
      var hh = parseInt(m[1], 10);
      var mm = parseInt(m[2], 10);
      var ap = m[3] ? m[3].toLowerCase() : '';
      if (ap === 'pm' && hh < 12) hh += 12;
      if (ap === 'am' && hh === 12) hh = 0;
      if (hh >= 0 && hh < 24 && mm >= 0 && mm < 60) {
        return hh * 60 + mm;
      }
    }
  }
  return null;
}

// Offline NOAA-style solar calculation (pure ES5, zenith 90.833 deg)
function computeSunTimes(lat, lon, date) {
  var rad = Math.PI / 180;
  var deg = 180 / Math.PI;
  var start = new Date(date.getFullYear(), 0, 0);
  var dayOfYear = Math.floor((date - start) / 86400000);
  var gamma = (2 * Math.PI / 365) * (dayOfYear - 1);

  var eqtime = 229.18 * (
    0.000075 +
    0.001868 * Math.cos(gamma) -
    0.032077 * Math.sin(gamma) -
    0.014615 * Math.cos(2 * gamma) -
    0.040849 * Math.sin(2 * gamma)
  );
  var decl = 0.006918 -
    0.399912 * Math.cos(gamma) +
    0.070257 * Math.sin(gamma) -
    0.006758 * Math.cos(2 * gamma) +
    0.000907 * Math.sin(2 * gamma) -
    0.002697 * Math.cos(3 * gamma) +
    0.00148 * Math.sin(3 * gamma);

  var latRad = lat * rad;
  var cosH = (Math.cos(90.833 * rad) / (Math.cos(latRad) * Math.cos(decl))) -
             (Math.tan(latRad) * Math.tan(decl));
  if (cosH > 1 || cosH < -1) {
    return null; // Polar day or night
  }
  var ha = Math.acos(cosH) * deg;
  var tzOffsetMin = -date.getTimezoneOffset(); // East positive
  var sunriseUtc = 720 - 4 * (lon + ha) - eqtime;
  var sunsetUtc = 720 - 4 * (lon - ha) - eqtime;

  var sr = Math.round(sunriseUtc + tzOffsetMin);
  var ss = Math.round(sunsetUtc + tzOffsetMin);
  sr = ((sr % 1440) + 1440) % 1440;
  ss = ((ss % 1440) + 1440) % 1440;
  return { sunriseMin: sr, sunsetMin: ss };
}

function cacheSunData(key, sunriseMin, sunsetMin, lat, lon) {
  try {
    localStorage.setItem(SUN_CACHE_KEY, JSON.stringify({
      day: key,
      sunriseMin: sunriseMin,
      sunsetMin: sunsetMin,
      lat: lat,
      lon: lon
    }));
  } catch (e) {}
}

function loadSunCache() {
  try {
    return JSON.parse(localStorage.getItem(SUN_CACHE_KEY) || 'null');
  } catch (e) {
    return null;
  }
}

function updateSunFromCoords(lat, lon, forceSend) {
  if (hasPluginSun) return false;
  var key = todayKey();
  if (!forceSend && sunComputedDay === key && latestSun) return true;
  var times = computeSunTimes(lat, lon, new Date());
  if (!times) return false;
  sunComputedDay = key;
  latestSun = { SUNRISE: times.sunriseMin, SUNSET: times.sunsetMin };
  cacheSunData(key, times.sunriseMin, times.sunsetMin, lat, lon);
  console.log('Computed sun times for (' + lat + ', ' + lon + '): ' +
              JSON.stringify(latestSun));
  sendLatest();
  return true;
}

function fallbackGeolocation() {
  if (hasPluginSun || geoRequested) return;
  if (!navigator.geolocation || typeof navigator.geolocation.getCurrentPosition !== 'function') {
    return;
  }
  geoRequested = true;
  navigator.geolocation.getCurrentPosition(
    function(pos) {
      geoRequested = false;
      if (hasPluginSun || savedCoords) return;
      savedCoords = { lat: pos.coords.latitude, lon: pos.coords.longitude };
      updateSunFromCoords(savedCoords.lat, savedCoords.lon, false);
    },
    function(err) {
      geoRequested = false;
      console.log('Geolocation sun fallback failed: ' + (err && err.message));
    },
    { timeout: 10000, maximumAge: 3600000 }
  );
}

function refreshFallbackSunTimes() {
  if (hasPluginSun) return;
  var key = todayKey();
  if (savedCoords) {
    updateSunFromCoords(savedCoords.lat, savedCoords.lon, false);
    return;
  }
  var cached = loadSunCache();
  if (cached) {
    if (typeof cached.lat === 'number' && typeof cached.lon === 'number') {
      savedCoords = { lat: cached.lat, lon: cached.lon };
      updateSunFromCoords(savedCoords.lat, savedCoords.lon, false);
      return;
    }
    if (cached.day === key &&
        typeof cached.sunriseMin === 'number' &&
        typeof cached.sunsetMin === 'number') {
      sunComputedDay = key;
      latestSun = { SUNRISE: cached.sunriseMin, SUNSET: cached.sunsetMin };
      sendLatest();
      return;
    }
  }
  fallbackGeolocation();
}

function subscribeToWeather() {
  if (typeof Pebble.subscribeToSource !== 'function') {
    refreshFallbackSunTimes();
    return;
  }
  try {
    Pebble.subscribeToSource({
      category: 'weather',
      item: 'location',
      properties: ['temperature', 'condition', 'condition_code', 'sunrise', 'sunset'],
      onData: function(update) {
        var here = update && update.instances && update.instances[0];
        if (!here || !here.properties) return;
        var props = here.properties;
        var w = {};

        var temp = extractTemperature(props.temperature);
        if (temp !== null) {
          w.TEMPERATURE = temp;
        }
        var cond = extractConditionCode(props);
        if (cond !== null) {
          w.CONDITIONS = cond;
        }
        if (Object.keys(w).length > 0) {
          latestWeather = w;
        }

        var sr = parseSunMinutes(props.sunrise);
        var ss = parseSunMinutes(props.sunset);
        if (sr !== null && ss !== null && sr >= 0 && sr <= 1439 && ss >= 0 && ss <= 1439) {
          hasPluginSun = true;
          sunComputedDay = todayKey();
          latestSun = { SUNRISE: sr, SUNSET: ss };
        }

        if (Object.keys(w).length === 0 && !(sr !== null && ss !== null)) return;
        console.log('Weather update: ' + JSON.stringify(w) +
                    (latestSun ? ' sun=' + JSON.stringify(latestSun) : ''));
        sendLatest();
      },
      onError: function(err) {
        console.log('Weather unavailable: ' + err.code + ' ' + err.message);
        refreshFallbackSunTimes();
      }
    });
  } catch (e) {
    console.log('Weather subscribeToSource failed: ' + e);
    refreshFallbackSunTimes();
  }
}

function subscribeToLocation() {
  if (typeof Pebble.subscribeToSource !== 'function') return;
  try {
    Pebble.subscribeToSource({
      category: 'preferences',
      item: 'weather_location',
      properties: ['latitude', 'longitude', 'current'],
      onData: function(update) {
        if (hasPluginSun) return;
        var instances = update && update.instances;
        if (!instances || instances.length === 0) {
          refreshFallbackSunTimes();
          return;
        }
        var chosen = instances[0];
        for (var i = 0; i < instances.length; i++) {
          var p = instances[i] && instances[i].properties;
          if (p && p.current && p.current.boolean && p.current.boolean.value === true) {
            chosen = instances[i];
            break;
          }
        }
        var props = chosen && chosen.properties;
        var lat = props && props.latitude && props.latitude.numericValue
                  ? Number(props.latitude.numericValue.value) : NaN;
        var lon = props && props.longitude && props.longitude.numericValue
                  ? Number(props.longitude.numericValue.value) : NaN;
        if (!isNaN(lat) && !isNaN(lon)) {
          savedCoords = { lat: lat, lon: lon };
          updateSunFromCoords(lat, lon, false);
        } else {
          refreshFallbackSunTimes();
        }
      },
      onError: function(err) {
        console.log('Saved location unavailable: ' + err.code + ' ' + err.message);
        refreshFallbackSunTimes();
      }
    });
  } catch (e) {
    console.log('Location subscribeToSource failed: ' + e);
    refreshFallbackSunTimes();
  }
}

function mergeSettings(overrides) {
  var result = {};
  var k;
  for (k in DEFAULTS) {
    if (Object.prototype.hasOwnProperty.call(DEFAULTS, k)) {
      result[k] = DEFAULTS[k];
    }
  }
  if (overrides && typeof overrides === 'object') {
    for (k in overrides) {
      if (Object.prototype.hasOwnProperty.call(overrides, k) &&
          Object.prototype.hasOwnProperty.call(DEFAULTS, k) &&
          overrides[k] !== undefined) {
        result[k] = overrides[k];
      }
    }
  }
  return result;
}

function loadSettings() {
  try {
    var raw = localStorage.getItem(SETTINGS_KEY);
    if (!raw) return mergeSettings(null);
    return mergeSettings(JSON.parse(raw));
  } catch (e) {
    return mergeSettings(null);
  }
}

function sendSettings(s) {
  var themeMode = Number(s.themeMode);
  if (isNaN(themeMode) || themeMode < 0 || themeMode > 2) themeMode = 0;
  var flickMode = Number(s.flickMode);
  if (isNaN(flickMode) || flickMode < 0 || flickMode > 3) flickMode = 1;
  var payload = {
    ThemeMode: themeMode,
    ShowDate: s.showDate ? 1 : 0,
    ShowWeather: s.showWeather ? 1 : 0,
    FlickMode: flickMode
  };
  console.log('Sending settings to watch: ' + JSON.stringify(payload));
  Pebble.sendAppMessage(payload,
    function() { console.log('Settings sent to watch'); },
    function(e) { console.log('Settings send failed: ' + JSON.stringify(e)); });
}

function buildConfigHtml(s) {
  function chk(v) { return v ? 'checked' : ''; }
  function sel(field, v) { return Number(field) === v ? 'selected' : ''; }
  function rchk(v) { return Number(s.themeMode) === v ? 'checked' : ''; }
  function swatch(bg, ring, accent) {
    return '<span class="sw">' +
      '<i style="background:' + bg + '"></i>' +
      '<i style="background:' + ring + '"></i>' +
      '<i style="background:' + accent + '"></i>' +
      '</span>';
  }

  return '<!DOCTYPE html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<title>Gran Turismo Crankset Settings</title>' +
    '<style>' +
    'body{font-family:-apple-system,sans-serif;background:#005555;color:#111;margin:0;padding:18px;}' +
    '.card{background:#ffffaa;border:2px solid #000;border-radius:14px;padding:18px;max-width:420px;margin:0 auto;}' +
    'h1{margin:0 0 2px;font-size:20px;color:#000;}' +
    'p.sub{margin:0 0 12px;font-size:12px;color:#005555;font-weight:600;}' +
    'h2{margin:16px 0 8px;font-size:12px;text-transform:uppercase;letter-spacing:.06em;color:#005555;}' +
    'label.row{display:flex;align-items:center;justify-content:space-between;padding:10px 12px;background:#fff;border:1px solid #005555;border-radius:10px;margin-bottom:8px;cursor:pointer;font-size:14px;}' +
    'label.trow{display:flex;align-items:center;justify-content:space-between;padding:9px 12px;background:#fff;border:1px solid #005555;border-radius:10px;margin-bottom:7px;cursor:pointer;font-size:14px;}' +
    '.tinfo{display:flex;align-items:center;gap:10px;}' +
    '.tname{display:flex;flex-direction:column;}' +
    '.tsub{font-size:11px;color:#005555;}' +
    '.sw{display:inline-flex;gap:3px;align-items:center;}' +
    '.sw i{display:inline-block;width:13px;height:13px;border-radius:50%;border:1px solid rgba(0,0,0,.35);}' +
    'select{width:100%;padding:10px;border:1px solid #005555;border-radius:10px;font-size:14px;background:#fff;color:#000;margin-bottom:6px;}' +
    'p.note{margin:4px 0 0;font-size:12px;color:#005555;}' +
    'button{width:100%;padding:12px;border:2px solid #000;border-radius:10px;background:#ff5500;color:#fff;font-size:16px;font-weight:700;margin-top:16px;cursor:pointer;}' +
    '</style></head><body><div class="card">' +
    '<h1>Gran Turismo Crankset</h1>' +
    '<p class="sub">Univega 1979 &bull; Watchface Settings</p>' +
    '<h2>Theme Mode</h2>' +
    '<label class="trow"><span class="tinfo"><input type="radio" name="theme" value="0" ' + rchk(0) + '><span class="tname"><strong>Auto (sunrise / sunset)</strong><span class="tsub">Bright Teal by day, Night after dark</span></span></span>' + swatch('#00aaaa', '#000000', '#ff5500') + '</label>' +
    '<label class="trow"><span class="tinfo"><input type="radio" name="theme" value="1" ' + rchk(1) + '><span class="tname"><strong>Always light (Bright Teal)</strong><span class="tsub">Teal dial &amp; black ink</span></span></span>' + swatch('#00aaaa', '#005555', '#ffffaa') + '</label>' +
    '<label class="trow"><span class="tinfo"><input type="radio" name="theme" value="2" ' + rchk(2) + '><span class="tname"><strong>Always dark (Night)</strong><span class="tsub">Black dial &amp; teal ring</span></span></span>' + swatch('#000000', '#00aaaa', '#ffffaa') + '</label>' +
    '<p class="note">Auto uses sunrise/sunset from the Pebble weather plugin, or local NOAA solar times if unavailable.</p>' +
    '<h2>Complications</h2>' +
    '<label class="row"><span>Show date (bottom-left)</span><input type="checkbox" id="showdate" ' + chk(s.showDate) + '></label>' +
    '<label class="row"><span>Show weather (bottom-right)</span><input type="checkbox" id="showweather" ' + chk(s.showWeather) + '></label>' +
    '<h2>Wrist-Flick Minute Porthole</h2>' +
    '<select id="flick">' +
    '<option value="1" ' + sel(s.flickMode, 1) + '>Battery &amp; Steps</option>' +
    '<option value="2" ' + sel(s.flickMode, 2) + '>Battery only</option>' +
    '<option value="3" ' + sel(s.flickMode, 3) + '>Steps only</option>' +
    '<option value="0" ' + sel(s.flickMode, 0) + '>Off</option>' +
    '</select>' +
    '<p class="note">Flick your wrist to peek at battery or today\'s steps in the minute cog (auto-reverts after 3.5s).</p>' +
    '<button id="save">Save Settings</button>' +
    '</div><script>' +
    'function getReturnTo(){' +
    'var q=window.location.search.replace(/^\\?/,"").split("&");' +
    'for(var i=0;i<q.length;i++){' +
    'var p=q[i].split("=");' +
    'if(decodeURIComponent(p[0]||"")==="return_to"){return decodeURIComponent(p.slice(1).join("="));}' +
    '}' +
    'return "pebblejs://close#";' +
    '}' +
    'document.getElementById("save").onclick=function(){' +
    'var te=document.querySelector("input[name=theme]:checked");' +
    'var cfg={' +
    'themeMode:te?parseInt(te.value,10):0,' +
    'showDate:document.getElementById("showdate").checked,' +
    'showWeather:document.getElementById("showweather").checked,' +
    'flickMode:parseInt(document.getElementById("flick").value,10)' +
    '};' +
    'document.location=getReturnTo()+encodeURIComponent(JSON.stringify(cfg));' +
    '};</script></body></html>';
}

Pebble.addEventListener('ready', function() {
  console.log('PebbleKit JS ready');
  subscribeToWeather();
  subscribeToLocation();
});

Pebble.addEventListener('showConfiguration', function() {
  var html = buildConfigHtml(loadSettings());
  Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(html));
});

Pebble.addEventListener('webviewclosed', function(e) {
  if (!e || !e.response) return;
  try {
    var cfg = mergeSettings(JSON.parse(decodeURIComponent(e.response)));
    localStorage.setItem(SETTINGS_KEY, JSON.stringify(cfg));
    sendSettings(cfg);
  } catch (err) {
    console.log('Config parse error: ' + err);
  }
});

Pebble.addEventListener('appmessage', function(e) {
  if (e.payload && e.payload.REQUEST_WEATHER) {
    if (!hasPluginSun && sunComputedDay !== todayKey()) {
      refreshFallbackSunTimes();
      return;
    }
    sendLatest();
  }
});
