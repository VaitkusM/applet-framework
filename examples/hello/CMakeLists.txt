# The smallest applet: copy this directory to start a new one.
af_add_applet(hello
  TITLE "Hello, applet-framework"
  SOURCES main.cc
  # A page that embeds the applet twice: see docs/embedding.md.
  FILES embed-demo.html embed-poster.png)
