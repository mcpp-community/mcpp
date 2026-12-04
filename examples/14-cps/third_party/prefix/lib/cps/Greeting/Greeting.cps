{
  "cps_version": "0.15.0",
  "name": "Greeting",
  "version": "1.0.0",
  "cps_path": "@prefix@/lib/cps/Greeting",
  "default_components": ["greeting"],
  "components": {
    "greeting": {
      "type": "interface",
      "includes": ["@prefix@/include/greeting"],
      "definitions": { "*": { "GREETING_TEXT": "\"hello from a CPS package\"" } }
    }
  }
}
