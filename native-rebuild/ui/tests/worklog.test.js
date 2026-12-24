import test from "node:test";
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { validHostMessage } from "../bridge.js";
import { createWorkLogEditor, validWorkLogOpen } from "../worklog.js";

const jsdomPath = process.env.LUME_JSDOM_PATH;
const { JSDOM } = jsdomPath ? createRequire(import.meta.url)(jsdomPath) : {};

const openMessage = { version: 1, type: "worklog-open", date: "2026-12-24", id: "n-abc" };
const noteMessage = (fields = {}) => ({
  version: 1, type: "notes-note", id: "n-abc", title: "工作记录 2026-12-24", body: "", date: "2026-12-24",
  createdAt: 1000, updatedAt: 2000, ...fields,
});
const stateMessage = (fields = {}) => ({
  version: 1, type: "notes-state", enabled: false, running: false, windowOpen: false, locked: false,
  material: "frosted-glass", loadStatus: "loaded", error: "", pinnedId: "", notes: [], result: "saved",
  savedId: "n-abc", saved: true, ...fields,
});

function setup() {
  const dom = new JSDOM("<!doctype html><html><body></body></html>", { url: "https://lume.local/index.html" });
  const calls = [];
  const bridge = { notes(action, fields = {}) { calls.push([action, fields]); return true; } };
  const editor = createWorkLogEditor({ document: dom.window.document, bridge });
  const dialog = dom.window.document.querySelector(".worklog-modal");
  const title = dialog.querySelector("[data-worklog-title]");
  const body = dialog.querySelector("[data-worklog-body]");
  const status = dialog.querySelector("[data-worklog-status]");
  const save = dialog.querySelector("[data-worklog-save]");
  return { dom, calls, editor, dialog, title, body, status, save };
}

test("work log open message is strictly validated", () => {
  assert.equal(validWorkLogOpen(openMessage), true);
  assert.equal(validWorkLogOpen({ ...openMessage, date: "2026-13-40" }), false);
  assert.equal(validWorkLogOpen({ ...openMessage, id: "../x" }), false);
  assert.equal(validWorkLogOpen({ ...openMessage, extra: 1 }), false);
  assert.equal(validHostMessage(openMessage), true);
  assert.equal(validHostMessage(noteMessage()), true);
  assert.equal(validHostMessage({ version: 1, type: "notes-chunk", id: "n-abc", index: 0 }), true);
  assert.equal(validHostMessage({ ...openMessage, type: "worklog-open2" }), false);
});

test("work log loads a dated note, saves edits and closes", { skip: !jsdomPath }, () => {
  const { calls, editor, dialog, title, body, save } = setup();
  assert.equal(editor.receive(openMessage), true);
  assert.equal(dialog.hasAttribute("open"), true);
  assert.equal(calls[0][0], "open");
  assert.deepEqual(calls[0][1], { id: "n-abc" });
  assert.equal(save.disabled, true);

  assert.equal(editor.receive(noteMessage({ body: "旧内容" })), true);
  assert.equal(title.value, "工作记录 2026-12-24");
  assert.equal(body.value, "旧内容");
  assert.equal(body.disabled, false);
  assert.equal(save.disabled, true, "unchanged text keeps save disabled");

  body.value = "今天完成了日历联动";
  body.dispatchEvent(new (dialog.ownerDocument.defaultView.Event)("input", { bubbles: true }));
  assert.equal(save.disabled, false);
  save.click();
  const savedCall = calls.at(-1);
  assert.equal(savedCall[0], "save");
  assert.equal(savedCall[1].part, "今天完成了日历联动");
  assert.equal(savedCall[1].count, 1);
  assert.equal(savedCall[1].index, 0);
  assert.equal(savedCall[1].baseUpdatedAt, 2000);

  assert.equal(editor.receive(stateMessage()), true);
  assert.equal(dialog.hasAttribute("open"), false, "a successful single-part save closes the editor");
  // The editor refreshes the note timestamp after saving.
  assert.equal(calls.at(-1)[0], "open");
});

test("work log saves long text in parts and handles conflicts", { skip: !jsdomPath }, () => {
  const { calls, editor, dialog, body, status, save } = setup();
  editor.receive(openMessage);
  editor.receive(noteMessage());
  const longText = "记".repeat(3400);
  body.value = longText;
  body.dispatchEvent(new (dialog.ownerDocument.defaultView.Event)("input", { bubbles: true }));
  save.click();
  assert.equal(calls.at(-1)[1].count, 2);
  assert.equal(calls.at(-1)[1].index, 0);
  assert.equal(editor.receive({ version: 1, type: "notes-chunk", id: "n-abc", index: 0 }), true);
  assert.equal(calls.at(-1)[1].index, 1);
  assert.equal(dialog.hasAttribute("open"), true);

  const conflict = stateMessage({ saved: false, error: "conflict" });
  assert.equal(editor.receive(conflict), true);
  assert.equal(dialog.hasAttribute("open"), true, "a conflict keeps the editor open");
  assert.match(status.textContent, /修改/);
  assert.equal(calls.at(-1)[0], "open", "a conflict reloads the latest text");
});
