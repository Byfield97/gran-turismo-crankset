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
    "type": "submit",
    "defaultValue": "Save Settings"
  }
];
