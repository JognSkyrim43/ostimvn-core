/* Dev tests: a script from a script pack played by the Director with timed reading (nobody clicks during an AI
   test). The DLL marks the thread with state.test (console command OSVTest). Progress shows on the top band and every
   step goes to OStimVN.log ("test: <name>: 3/16 hug ok", "PASS", "FAIL at '<step>': <why>"). While it runs the
   speed, modes and choices are locked, so the test only visits its own scenes. */
(function () {
  "use strict";
  const T = window.Test = {
    get running() { return Director.active && Director.auto; },
    onState() { /* the Director follows the state */ },
    run(name) {
      Bridge.call("auto", { on: false }).catch(() => {});   // the thread starts without auto mode; a safety net
      if (!Director.begin(Director.st, { name, auto: true })) Bridge.log("test: unknown test '" + name + "'", "error");
    },
    cancel(why) {
      if (!T.running) return;
      Bridge.log("test: " + Director.name + ": stopped (" + why + ")");
      Director.stop();
    },
  };
})();
