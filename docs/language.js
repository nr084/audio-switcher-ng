const buttons = [...document.querySelectorAll(".languages button")];

function selectLanguage(language) {
  document.documentElement.lang = language;
  for (const element of document.querySelectorAll("[data-ru][data-en]")) {
    element.textContent = element.dataset[language];
  }
  for (const image of document.querySelectorAll("[data-alt-ru][data-alt-en]")) {
    image.alt = image.getAttribute(`data-alt-${language}`);
  }
  for (const button of buttons) {
    button.setAttribute("aria-pressed", String(button.value === language));
  }
}

for (const button of buttons) {
  button.addEventListener("click", () => selectLanguage(button.value));
}
for (const element of document.querySelectorAll("[data-release]")) {
  if (window.audioSwitcherRelease) element.textContent = `v${window.audioSwitcherRelease}`;
}
selectLanguage(navigator.language.toLowerCase().startsWith("ru") ? "ru" : "en");
