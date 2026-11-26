import { MenuOpenEvent } from "skyrimPlatform";
import { ClientListener, CombinedController, Sp } from "./clientListener";

// FusPvP: menus blocked in multiplayer. The skills menu (StatsMenu) is closed
// by SkyrimPlatform as soon as it opens (it cannot run unpaused, and a paused
// menu would let a player freeze his game). This service tells the player
// why, in the FusPvP chat (data/ui/hud.html).

const MESSAGES: Record<string, string> = {
  StatsMenu: "Le menu des compétences est désactivé sur FusPvP.",
};

/** Not repeated more often than this (the menu may be reopened in a row). */
const REPEAT_MS = 3000;

export class FuspvpBlockedMenusService extends ClientListener {
  constructor(private sp: Sp, private controller: CombinedController) {
    super();
    this.controller.on("menuOpen", (e: MenuOpenEvent) => this.onMenuOpen(e));
  }

  private onMenuOpen(e: MenuOpenEvent): void {
    const text = MESSAGES[e.name];
    if (!text || Date.now() - this.lastAt < REPEAT_MS) return;
    this.lastAt = Date.now();
    const msg = JSON.stringify([{ kind: "chat", text, system: true }]);
    this.sp.browser.executeJavaScript(`window.fuspvpReceive && window.fuspvpReceive(${msg})`);
  }

  private lastAt = 0;
}
