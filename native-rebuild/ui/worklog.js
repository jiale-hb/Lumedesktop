// In-page work log editor: the calendar's work-log entry opens this dialog
// in the manager page instead of a second WebView2 window. It edits the
// dated note owned by the native notes session through the regular notes
// command/reply protocol (open, save in parts, state receipts).
import { t } from "./localization.js";
import { splitBody } from "./notes.js";

const MAX_TITLE_BYTES = 600;
const MAX_BODY_BYTES = 1000000;
const encoder = new TextEncoder();
const bytes = (value) => encoder.encode(value).length;
const DATE = /^\d{4}-\d{2}-\d{2}$/;
const ID = /^[a-z0-9-]{1,64}$/;
const WEEKDAYS = ["周日", "周一", "周二", "周三", "周四", "周五", "周六"];

function realDate(value) {
  if (typeof value !== "string" || !DATE.test(value)) return false;
  const year = Number(value.slice(0, 4)), month = Number(value.slice(5, 7)), day = Number(value.slice(8, 10));
  if (year < 1 || month < 1 || month > 12 || day < 1) return false;
  const leap = (year % 4 === 0 && year % 100 !== 0) || year % 400 === 0;
  const days = [31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31];
  return day <= days[month - 1];
}

export function validWorkLogOpen(message) {
  return !!message && typeof message === "object" && !Array.isArray(message) &&
    Object.keys(message).length === 4 && message.version === 1 && message.type === "worklog-open" &&
    realDate(message.date) && typeof message.id === "string" && ID.test(message.id);
}

function formatDay(day) {
  const [year, month, date] = day.split("-").map(Number);
  const weekday = new Date(year, month - 1, date).getDay();
  return `${year}年${month}月${date}日 ${WEEKDAYS[weekday] || ""}`.trim();
}

function errorText(error) {
  if (error === "conflict") return t("这条记录刚在别处被修改，已载入最新内容，请再保存一次。", "This entry was just changed elsewhere. The latest text is loaded; please save again.");
  if (error === "limit") return t("便签数量已达上限，无法新建。", "The note limit is reached; a new entry cannot be created.");
  if (error === "invalid") return t("内容格式无效，无法保存。", "The text is not valid and cannot be saved.");
  if (error === "save") return t("写入失败，请检查磁盘空间后重试。", "Saving failed. Check disk space and try again.");
  if (error === "load") return t("便签数据加载失败。", "Notes could not be loaded.");
  return t("保存失败，请稍后重试。", "Saving failed. Please try again.");
}

export function createWorkLogEditor({ document, bridge } = {}) {
  if (!document?.body) throw new TypeError("A document with a body is required");
  const dialog = document.createElement("dialog");
  dialog.className = "worklog-modal";
  dialog.setAttribute("aria-modal", "true");
  dialog.setAttribute("aria-labelledby", "worklog-title");
  dialog.innerHTML = `
    <div class="worklog-card">
      <header class="worklog-header">
        <div class="worklog-heading">
          <span class="worklog-kicker">${t("工作记录", "Work log")}</span>
          <h2 class="worklog-day" id="worklog-title" data-worklog-day></h2>
        </div>
        <button type="button" class="worklog-close" data-worklog-close aria-label="${t("关闭", "Close")}" title="${t("关闭", "Close")}">&#xE8BB;</button>
      </header>
      <label class="worklog-field">
        <span class="worklog-label">${t("标题", "Title")}</span>
        <input type="text" class="worklog-title" data-worklog-title maxlength="120" autocomplete="off" spellcheck="false" placeholder="${t("工作记录", "Work log")}">
      </label>
      <label class="worklog-field worklog-field--body">
        <span class="worklog-label">${t("今天做了什么", "What did you work on today")}</span>
        <textarea class="worklog-body" data-worklog-body spellcheck="false" placeholder="${t("记录今天的工作内容、进展和待跟进事项…", "Record today's work, progress and follow-ups…")}"></textarea>
      </label>
      <p class="worklog-status" data-worklog-status role="status"></p>
      <div class="worklog-actions">
        <button type="button" class="worklog-button" data-worklog-close>${t("关闭", "Close")}</button>
        <button type="button" class="worklog-button worklog-button--primary" data-worklog-save>${t("保存", "Save")}</button>
      </div>
    </div>`;
  document.body.append(dialog);

  const dayText = dialog.querySelector("[data-worklog-day]");
  const titleInput = dialog.querySelector("[data-worklog-title]");
  const bodyInput = dialog.querySelector("[data-worklog-body]");
  const status = dialog.querySelector("[data-worklog-status]");
  const saveButton = dialog.querySelector("[data-worklog-save]");
  let current = null;
  let save = null;
  let closeAfterSave = false;

  const showDialog = () => {
    try {
      if (typeof dialog.showModal === "function") dialog.showModal();
    } catch {
    }
    if (!dialog.open && !dialog.hasAttribute("open")) dialog.setAttribute("open", "");
  };
  const hideDialog = () => {
    try {
      if (typeof dialog.close === "function") dialog.close();
    } catch {
    }
    if (dialog.hasAttribute("open")) dialog.removeAttribute("open");
  };

  function setStatus(text, error = false) {
    status.textContent = text || "";
    status.classList.toggle("is-error", !!error);
  }

  function syncInputs() {
    const busy = !current || !current.loaded || current.saving;
    titleInput.disabled = busy;
    bodyInput.disabled = busy;
    saveButton.disabled = busy || (!!current && !current.dirty);
  }

  function inputsDiffer() {
    if (!current) return false;
    return titleInput.value !== current.baseTitle || bodyInput.value !== current.baseBody;
  }

  function refreshDirty() {
    if (!current) return;
    current.dirty = inputsDiffer();
    syncInputs();
  }

  function load(id) {
    if (!bridge?.notes?.("open", { id })) setStatus(t("便签数据暂不可用，无法读取这条记录。", "Notes are unavailable; this entry cannot be loaded."), true);
  }

  function open(message) {
    if (!validWorkLogOpen(message)) return false;
    if (dialog.open && current?.id === message.id) {
      bodyInput.focus();
      return true;
    }
    save = null;
    closeAfterSave = false;
    current = { id: message.id, date: message.date, loaded: false, saving: false, dirty: false, baseTitle: "", baseBody: "", updatedAt: 0 };
    dayText.textContent = formatDay(message.date);
    titleInput.value = "";
    bodyInput.value = "";
    dialog.classList.remove("is-error");
    setStatus(t("正在加载…", "Loading…"));
    syncInputs();
    if (!dialog.open && !dialog.hasAttribute("open")) showDialog();
    load(message.id);
    return true;
  }

  function close() {
    if (!dialog.open && !dialog.hasAttribute("open")) return;
    save = null;
    current = null;
    closeAfterSave = false;
    hideDialog();
    titleInput.value = "";
    bodyInput.value = "";
    setStatus("");
  }

  function requestClose() {
    if (current?.saving) {
      closeAfterSave = true;
      return;
    }
    close();
  }

  function sendPart() {
    if (!save) return;
    const ok = bridge?.notes?.("save", {
      id: save.id,
      title: save.title,
      part: save.parts[save.index],
      index: save.index,
      count: save.parts.length,
      baseUpdatedAt: save.baseUpdatedAt,
    });
    if (!ok) {
      save = null;
      current.saving = false;
      syncInputs();
      setStatus(errorText("invalid"), true);
    }
  }

  function startSave() {
    if (!current || !current.loaded || current.saving) return;
    if (!current.dirty) {
      close();
      return;
    }
    let title = titleInput.value.replace(/[\r\n]+/g, " ").trim();
    const body = bodyInput.value;
    if (!title) title = `${t("工作记录", "Work log")} ${current.date}`;
    if (bytes(body) > MAX_BODY_BYTES || bytes(title) > MAX_TITLE_BYTES) {
      setStatus(t("内容过长，无法保存（正文上限约 1 MB）。", "Too long to save (about 1 MB limit)."), true);
      return;
    }
    save = { id: current.id, title, body, parts: splitBody(body, title, current.id), index: 0, baseUpdatedAt: current.updatedAt };
    current.saving = true;
    closeAfterSave = false;
    syncInputs();
    setStatus(t("正在保存…", "Saving…"));
    sendPart();
  }

  function receive(message) {
    if (message?.type === "worklog-open") {
      open(message);
      return true;
    }
    if (!current) return false;
    if ((message?.type === "notes-note" || message?.type === "notes-update") && message.id === current.id) {
      // A save receipt triggers this refresh; keep text typed while saving.
      const dirtyNow = inputsDiffer();
      current.updatedAt = message.updatedAt;
      current.loaded = true;
      if (!dirtyNow || !current.saving) {
        titleInput.value = message.title;
        bodyInput.value = message.body;
        current.date = message.date || current.date;
        current.baseTitle = message.title;
        current.baseBody = message.body;
        current.dirty = false;
      }
      if (!current.saving) setStatus("");
      syncInputs();
      return true;
    }
    if (message?.type === "notes-chunk" && save && message.id === save.id && message.index === save.index) {
      if (save.index + 1 < save.parts.length) {
        save.index++;
        sendPart();
      }
      return true;
    }
    if (message?.type === "notes-state" && save && message.savedId === save.id) {
      if (message.result === "saved" && message.saved) {
        const done = save;
        save = null;
        current.saving = false;
        current.baseTitle = done.title;
        current.baseBody = done.body;
        current.dirty = inputsDiffer();
        load(done.id);
        syncInputs();
        if (!current.dirty) {
          closeAfterSave = false;
          close();
        } else {
          setStatus(t("已保存；保存期间的新修改尚未写入。", "Saved; edits made while saving are not stored yet."));
        }
        return true;
      }
      const failed = message.result === "saved" || message.result === "applied";
      if (failed) {
        save = null;
        current.saving = false;
        closeAfterSave = false;
        syncInputs();
        if (message.error === "conflict") {
          setStatus(errorText("conflict"), true);
          load(current.id);
        } else {
          setStatus(errorText(message.error), true);
        }
        return true;
      }
    }
    return false;
  }

  titleInput.addEventListener("input", () => {
    setStatus("");
    refreshDirty();
  });
  bodyInput.addEventListener("input", () => {
    setStatus("");
    refreshDirty();
  });
  saveButton.addEventListener("click", startSave);
  dialog.querySelectorAll("[data-worklog-close]").forEach((button) => button.addEventListener("click", requestClose));
  dialog.addEventListener("cancel", (event) => {
    event.preventDefault();
    requestClose();
  });
  // Keep clicks on the backdrop from dismissing the editor with unsaved text.
  dialog.addEventListener("mousedown", (event) => {
    if (event.target === dialog) event.preventDefault();
  });
  dialog.addEventListener("keydown", (event) => {
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "s") {
      event.preventDefault();
      startSave();
    }
  });

  return {
    open,
    receive,
    close,
    dispose() {
      current = null;
      save = null;
      if (dialog.open) dialog.close();
      dialog.remove();
    },
  };
}
