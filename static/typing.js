// Page -> Unreal: ue4("typingOn" / "typingOff", {}) when a text field gets / loses the focus, so the
// game ignores its hotkeys (M = menu) while the player types. UI/taskcreator.html has the same code.
(function () {
    const NO_TEXT = ["button", "submit", "reset", "checkbox", "radio", "range", "file", "color", "image"];
    let typing = null;

    function isTextField(el) {
        return !!el && (el.tagName === "TEXTAREA" || (el.tagName === "INPUT" && NO_TEXT.indexOf(el.type) < 0));
    }

    function setTyping(on) {
        if (on !== typing && typeof ue4 === "function") {
            typing = on;
            ue4(on ? "typingOn" : "typingOff", {});
        }
    }

    document.addEventListener("focusin", function (e) { setTyping(isTextField(e.target)); });
    document.addEventListener("focusout", function (e) {
        if (!isTextField(e.relatedTarget)) { setTyping(false); }
    });
    // Map and curves keep the focus in the field when they are clicked: leave it here
    document.addEventListener("mousedown", function (e) {
        const field = document.activeElement;
        if (isTextField(field) && !field.contains(e.target)) { field.blur(); }
    }, true);
    // A new page starts clean, whatever the last one sent
    window.addEventListener("load", function () {
        setTimeout(function () { typing = null; setTyping(isTextField(document.activeElement)); }, 600);
    });
})();
