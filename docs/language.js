const buttons = [...document.querySelectorAll(".languages button")];

function selectLanguage(language) {
  document.documentElement.lang = language;
  for (const element of document.querySelectorAll("[data-ru][data-en]")) {
    element.textContent = element.dataset[language];
  }
  for (const button of buttons) {
    button.setAttribute("aria-pressed", String(button.value === language));
  }
}

for (const button of buttons) {
  button.addEventListener("click", () => selectLanguage(button.value));
}
selectLanguage(navigator.language.toLowerCase().startsWith("ru") ? "ru" : "en");
