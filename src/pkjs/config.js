module.exports = [
  {
    "type": "heading",
    "defaultValue": "Gran Turismo Crankset"
  },
  {
    "type": "text",
    "defaultValue": "Weather and sunrise/sunset come from the Pebble app's built-in weather plugin, using your chosen provider, locations, and units."
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Theme"
      },
      {
        "type": "radiogroup",
        "messageKey": "ThemeMode",
        "label": "Light / dark mode",
        "defaultValue": "0",
        "serializeValueAs": "integer",
        "options": [
          { "label": "Auto (sunrise / sunset)", "value": "0" },
          { "label": "Always light (Bright Teal)", "value": "1" },
          { "label": "Always dark (Night)", "value": "2" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Complications"
      },
      {
        "type": "toggle",
        "messageKey": "ShowDate",
        "label": "Show date (bottom-left)",
        "defaultValue": true
      },
      {
        "type": "toggle",
        "messageKey": "ShowWeather",
        "label": "Show weather (bottom-right)",
        "defaultValue": true
      },
      {
        "type": "radiogroup",
        "messageKey": "FlickMode",
        "label": "Wrist-flick minute porthole",
        "defaultValue": "1",
        "serializeValueAs": "integer",
        "options": [
          { "label": "Battery & Steps", "value": "1" },
          { "label": "Battery only", "value": "2" },
          { "label": "Steps only", "value": "3" },
          { "label": "Off (always minutes)", "value": "0" }
        ]
      }
    ]
  },
  {
    "type": "submit",
    "defaultValue": "Save Settings"
  }
];
