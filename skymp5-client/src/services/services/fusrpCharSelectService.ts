import { logTrace, logError } from "../../logging";
import { ConnectionMessage } from "../events/connectionMessage";
import { CustomPacketMessage } from "../messages/customPacketMessage";
import { MsgType } from "../../messages";
import { ClientListener, CombinedController, Sp } from "./clientListener";
import { BrowserMessageEvent, Menu, MenuOpenEvent } from "skyrimPlatform";

// FusRP: character selection in the Skyrim main menu, before spawning.
// The server (spawn.ts, setting "fusrpCharacterSelect") sends a
// "fusrpCharSelect" custom packet when the player already has a character.
// We load the FusRP UI page (served by the game server, data/ui/hud.html),
// show the "Play / Delete character" screen, and send the choice back as a
// "fusrpCharChoice" custom packet.
const FUSRP_UI_HTTP_PORT = 3000;
const FUSRP_UI_RELOAD_MS = 3000;

export class FusrpCharSelectService extends ClientListener {
  constructor(private sp: Sp, private controller: CombinedController) {
    super();
    this.controller.emitter.on("customPacketMessage", (e) => this.onCustomPacketMessage(e));
    this.controller.on("browserMessage", (e) => this.onBrowserMessage(e));
    this.controller.on("tick", () => this.onTick());
    this.controller.on("menuOpen", (e) => this.onMenuOpen(e));
    this.debug("service started");
  }

  // The packet can arrive as soon as the main menu shows, before the in-game
  // browser is ready: a loadUrl at that moment is silently lost. Reload the
  // page every few seconds until it answers "fusrp-ready".
  // The racemenu must get mouse and keyboard: never leave the browser focused.
  private onMenuOpen(e: MenuOpenEvent): void {
    if (e.name !== Menu.RaceSex) {
      return;
    }
    this.debug("racemenu open, browser focused =", this.sp.browser.isFocused());
    this.sp.browser.setFocused(false);
  }

  private onTick(): void {
    const focused = this.sp.browser.isFocused();
    if (focused !== this.lastFocused) {
      this.lastFocused = focused;
      this.debug("browser focused =", focused);
    }
    if (this.pendingName === null || this.pageReady) {
      return;
    }
    if (Date.now() - this.lastLoadMoment > FUSRP_UI_RELOAD_MS) {
      this.loadPage();
    }
  }

  // Debug trace written to Data/Platform/PluginsNoLoad/fusrp-debug-no-load.js
  private debug(...args: unknown[]): void {
    try {
      this.debugLines.push(`${new Date().toISOString()} ${args.map((a) => String(a)).join(" ")}`);
      // @ts-expect-error (folder argument exists in SkyrimPlatform 2.9)
      this.sp.writePlugin("fusrp-debug-no-load", "/*\n" + this.debugLines.slice(-200).join("\n") + "\n*/", "PluginsNoLoad");
    } catch (e) {
      // ignore
    }
  }

  private loadPage(): void {
    this.debug("loadPage");
    this.lastLoadMoment = Date.now();
    const ip = this.sp.settings["skymp5-client"]["server-ip"] as string;
    this.sp.browser.setVisible(true);
    this.sp.browser.setFocused(true);
    const url = `http://${ip}:${FUSRP_UI_HTTP_PORT}/ui/hud.html?v=${Date.now()}`;
    this.sp.browser.loadUrl(url);
    // SkyrimPlatform (tilted) only applies loadUrl when the mouse moves while a
    // cursor menu (e.g. the main menu) is open; executeJavaScript is immediate.
    this.sp.browser.executeJavaScript(`window.location.href = ${JSON.stringify(url)};`);
  }

  private onCustomPacketMessage(event: ConnectionMessage<CustomPacketMessage>): void {
    let content: Record<string, unknown>;
    try {
      content = JSON.parse(event.message.contentJsonDump);
    } catch (e) {
      return;
    }
    if (content["customPacketType"] !== "fusrpCharSelect") {
      return;
    }
    this.pendingName = String(content["name"] ?? "");
    this.debug("packet fusrpCharSelect", this.pendingName);
    logTrace(this, "Character selection requested for", this.pendingName);

    this.pageReady = false;
    this.loadPage();
    // The page answers "fusrp-ready" once loaded, then we show the screen.
  }

  private onBrowserMessage(e: BrowserMessageEvent): void {
    const args = e.arguments || [];
    this.debug("browserMessage", JSON.stringify(args));
    if (args[0] === "fusrp-ready" && this.pendingName !== null) {
      this.pageReady = true;
      this.sp.browser.executeJavaScript(
        `window.fusrpReceive && window.fusrpReceive(${JSON.stringify([{ id: 0, kind: "char-select", name: this.pendingName }])})`,
      );
      return;
    }
    if (args[0] === "fusrp-char" && this.pendingName !== null) {
      const choice = args[1] === "delete" ? "delete" : "play";
      this.pendingName = null;
      this.sp.browser.setFocused(false);
      const message: CustomPacketMessage = {
        t: MsgType.CustomPacket,
        contentJsonDump: JSON.stringify({ customPacketType: "fusrpCharChoice", choice }),
      };
      this.controller.emitter.emit("sendMessage", { message, reliability: "reliable" });
      logTrace(this, "Character choice sent:", choice);
    }
  }

  private pendingName: string | null = null;
  private pageReady = false;
  private debugLines: string[] = [];
  private lastFocused = false;
  private lastLoadMoment = 0;
}
