import { ClientListener, CombinedController, Sp } from "./clientListener";

// FusPvP: what happens when the connection to the game server is lost (kicked,
// server stopped, network down). Once the player has been connected at least
// once in this session:
//  - after LOST_NOTICE_MS without connection, the FusPvP HUD shows
//    "DÉCONNECTÉ" (under the logo) and a countdown;
//  - QUIT_AFTER_MS later, the game closes by itself, without confirmation.
// A reconnection before that cancels everything. Never armed before the first
// connection (game started while the server is down: nothing happens).

const CHECK_MS = 500;
const LOST_NOTICE_MS = 10_000;
const QUIT_AFTER_MS = 20_000;

export class FuspvpConnectionWatchService extends ClientListener {
  private armed = false;
  private lostSince = 0;
  private lastCheck = 0;
  private lastSentSecond = -1;
  private quitting = false;

  constructor(private sp: Sp, private controller: CombinedController) {
    super();
    this.controller.on("update", () => this.onUpdate());
  }

  private onUpdate(): void {
    const now = Date.now();
    if (now - this.lastCheck < CHECK_MS || this.quitting) return;
    this.lastCheck = now;

    let connected = false;
    try {
      connected = this.sp.mpClientPlugin.isConnected();
    } catch (e) {
      return;
    }
    if (connected) {
      this.armed = true;
      if (this.lostSince) this.tellHud(null);
      this.lostSince = 0;
      return;
    }
    if (!this.armed) return;
    if (!this.lostSince) this.lostSince = now;

    const lostMs = now - this.lostSince;
    if (lostMs < LOST_NOTICE_MS) return;
    const left = Math.max(0, Math.ceil((LOST_NOTICE_MS + QUIT_AFTER_MS - lostMs) / 1000));
    if (left !== this.lastSentSecond) this.tellHud(left);
    if (lostMs >= LOST_NOTICE_MS + QUIT_AFTER_MS) {
      this.quitting = true;
      this.sp.printConsole("FusPvP: connection to the server lost, closing the game");
      this.sp.Debug.quitGame();
    }
  }

  /** null = connected again; number = seconds before the game closes. */
  private tellHud(secondsLeft: number | null): void {
    this.lastSentSecond = secondsLeft === null ? -1 : secondsLeft;
    try {
      this.sp.browser.executeJavaScript(
        `window.fuspvpConnectionLost && window.fuspvpConnectionLost(${JSON.stringify(secondsLeft)})`
      );
    } catch (e) {
      // browser not ready: nothing to show
    }
  }
}
