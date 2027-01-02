#include "chrome/browser/krypton_agent/step_rules.h"

#include <algorithm>
#include <span>
#include <string>

#include "base/i18n/case_conversion.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/krypton_agent/organization.h"
#include "chrome/browser/krypton_agent/page_keys.h"
#include "chrome/browser/krypton_agent/page_reader.h"
#include "components/optimization_guide/proto/features/common_quality_data.pb.h"
#include "third_party/icu/source/common/unicode/uchar.h"

namespace krypton_agent {
namespace {

namespace proto = optimization_guide::proto;

// Words in folded case. A label has to contain them as whole words.
constexpr std::u16string_view kConsequentialWords[] = {
    // English
    u"buy",
    u"purchase",
    u"order",
    u"checkout",
    u"check out",
    u"pay",
    u"send",
    u"post",
    u"publish",
    u"submit",
    u"delete",
    u"remove",
    u"confirm",
    u"accept",
    u"agree",
    u"approve",
    u"authorize",
    u"authorise",
    u"grant",
    u"sign in",
    u"log in",
    u"login",
    u"sign up",
    u"register",
    u"subscribe",
    u"unsubscribe",
    u"book",
    u"reserve",
    u"donate",
    u"transfer",
    u"reply",
    u"upload",
    // Spanish
    u"comprar",
    u"pedir",
    u"realizar pedido",
    u"hacer pedido",
    u"pagar",
    u"enviar",
    u"publicar",
    u"eliminar",
    u"borrar",
    u"quitar",
    u"confirmar",
    u"aceptar",
    u"aprobar",
    u"autorizar",
    u"conceder",
    u"iniciar sesión",
    u"acceder",
    u"registrarse",
    u"regístrate",
    u"suscribirse",
    u"suscribirme",
    u"reservar",
    u"donar",
    u"transferir",
    u"responder",
    u"subir",
    // German
    u"kaufen",
    u"bestellen",
    u"zahlen",
    u"bezahlen",
    u"senden",
    u"absenden",
    u"abschicken",
    u"posten",
    u"veröffentlichen",
    u"löschen",
    u"entfernen",
    u"bestätigen",
    u"akzeptieren",
    u"annehmen",
    u"zustimmen",
    u"genehmigen",
    u"autorisieren",
    u"anmelden",
    u"einloggen",
    u"registrieren",
    u"abonnieren",
    u"buchen",
    u"reservieren",
    u"spenden",
    u"überweisen",
    u"antworten",
    u"hochladen",
    // French
    u"acheter",
    u"commander",
    u"payer",
    u"envoyer",
    u"publier",
    u"soumettre",
    u"supprimer",
    u"retirer",
    u"confirmer",
    u"valider",
    u"accepter",
    u"approuver",
    u"autoriser",
    u"se connecter",
    u"connexion",
    u"s inscrire",
    u"inscription",
    u"s abonner",
    u"réserver",
    u"faire un don",
    u"transférer",
    u"répondre",
    u"téléverser",
    u"importer",
    // Portuguese
    u"fazer pedido",
    u"postar",
    u"excluir",
    u"apagar",
    u"remover",
    u"aceitar",
    u"concordar",
    u"aprovar",
    u"entrar",
    u"iniciar sessão",
    u"fazer login",
    u"cadastrar",
    u"registar",
    u"registrar",
    u"inscrever se",
    u"assinar",
    u"doar",
    u"carregar",
    // Italian
    u"acquista",
    u"compra",
    u"ordina",
    u"paga",
    u"invia",
    u"pubblica",
    u"elimina",
    u"rimuovi",
    u"conferma",
    u"accetta",
    u"accetto",
    u"approva",
    u"autorizza",
    u"concedi",
    u"accedi",
    u"registrati",
    u"iscriviti",
    u"abbonati",
    u"prenota",
    u"dona",
    u"trasferisci",
    u"rispondi",
    u"carica",
    // Dutch
    u"kopen",
    u"koop",
    u"betalen",
    u"betaal",
    u"verzenden",
    u"versturen",
    u"plaatsen",
    u"publiceren",
    u"indienen",
    u"verwijderen",
    u"bevestigen",
    u"accepteren",
    u"akkoord",
    u"goedkeuren",
    u"machtigen",
    u"inloggen",
    u"aanmelden",
    u"registreren",
    u"abonneren",
    u"boeken",
    u"reserveren",
    u"doneren",
    u"overmaken",
    u"beantwoorden",
    u"uploaden",
    // Polish
    u"kup",
    u"kupuję",
    u"zamów",
    u"zapłać",
    u"wyślij",
    u"opublikuj",
    u"prześlij",
    u"usuń",
    u"potwierdź",
    u"akceptuj",
    u"akceptuję",
    u"zgadzam się",
    u"zatwierdź",
    u"autoryzuj",
    u"zaloguj",
    u"zaloguj się",
    u"zarejestruj",
    u"zarejestruj się",
    u"subskrybuj",
    u"zarezerwuj",
    u"rezerwuj",
    u"przekaż",
    u"odpowiedz",
    // Russian
    u"купить",
    u"заказать",
    u"оформить заказ",
    u"оплатить",
    u"отправить",
    u"опубликовать",
    u"удалить",
    u"убрать",
    u"подтвердить",
    u"принять",
    u"согласен",
    u"согласиться",
    u"одобрить",
    u"разрешить",
    u"войти",
    u"зарегистрироваться",
    u"регистрация",
    u"подписаться",
    u"забронировать",
    u"пожертвовать",
    u"перевести",
    u"ответить",
    u"загрузить",
    // Turkish
    u"satın al",
    u"sipariş ver",
    u"öde",
    u"gönder",
    u"paylaş",
    u"yayınla",
    u"sil",
    u"kaldır",
    u"onayla",
    u"kabul et",
    u"kabul ediyorum",
    u"yetkilendir",
    u"izin ver",
    u"giriş yap",
    u"oturum aç",
    u"kaydol",
    u"üye ol",
    u"abone ol",
    u"rezervasyon yap",
    u"bağış yap",
    u"aktar",
    u"yanıtla",
    u"yükle",
};

// Languages that don't set words apart by spaces, or that change their ends.
constexpr std::u16string_view kConsequentialParts[] = {
    // Japanese
    u"購入",
    u"注文",
    u"支払",
    u"送信",
    u"投稿",
    u"公開",
    u"提出",
    u"削除",
    u"確認する",
    u"確定",
    u"同意",
    u"承認",
    u"許可",
    u"ログイン",
    u"サインイン",
    u"登録",
    u"申し込",
    u"予約",
    u"寄付",
    u"振込",
    u"送金",
    u"返信",
    u"アップロード",
    // Chinese
    u"购买",
    u"購買",
    u"下单",
    u"下單",
    u"订购",
    u"訂購",
    u"支付",
    u"付款",
    u"结账",
    u"結帳",
    u"发送",
    u"發送",
    u"傳送",
    u"发布",
    u"發佈",
    u"发表",
    u"發表",
    u"提交",
    u"删除",
    u"刪除",
    u"移除",
    u"确认",
    u"確認",
    u"接受",
    u"批准",
    u"授权",
    u"授權",
    u"登录",
    u"登錄",
    u"登入",
    u"注册",
    u"註冊",
    u"订阅",
    u"訂閱",
    u"预订",
    u"預訂",
    u"捐赠",
    u"捐款",
    u"转账",
    u"轉帳",
    u"回复",
    u"回覆",
    u"上传",
    u"上傳",
    // Korean
    u"구매",
    u"주문",
    u"결제",
    u"보내기",
    u"전송",
    u"게시",
    u"제출",
    u"삭제",
    u"제거",
    u"확인",
    u"동의",
    u"수락",
    u"승인",
    u"허용",
    u"로그인",
    u"가입",
    u"등록",
    u"구독",
    u"예약",
    u"기부",
    u"송금",
    u"이체",
    u"답장",
    u"업로드",
    // Hindi
    u"खरीद",
    u"ख़रीद",
    u"ऑर्डर",
    u"भुगतान",
    u"भेजें",
    u"पोस्ट",
    u"प्रकाशित",
    u"सबमिट",
    u"हटाएं",
    u"हटाएँ",
    u"मिटाएं",
    u"पुष्टि",
    u"स्वीकार",
    u"सहमत",
    u"अनुमति",
    u"साइन इन",
    u"लॉग इन",
    u"लॉगिन",
    u"पंजीकरण",
    u"रजिस्टर",
    u"सदस्यता",
    u"बुक करें",
    u"दान",
    u"ट्रांसफर",
    u"जवाब दें",
    u"अपलोड",
    // Arabic
    u"شراء",
    u"اشتر",
    u"طلب",
    u"ادفع",
    u"دفع",
    u"إرسال",
    u"أرسل",
    u"نشر",
    u"تقديم",
    u"حذف",
    u"إزالة",
    u"تأكيد",
    u"قبول",
    u"أوافق",
    u"موافق",
    u"تفويض",
    u"السماح",
    u"تسجيل",
    u"اشتراك",
    u"حجز",
    u"احجز",
    u"تبرع",
    u"تحويل",
    u"رد على",
    u"الرد",
    u"رفع",
};

constexpr std::u16string_view kSearchWords[] = {
    u"search",  u"find",       u"filter",    u"go",       u"sort",
    u"look up", u"buscar",     u"busca",     u"filtrar",  u"ordenar",
    u"suchen",  u"suche",      u"finden",    u"filtern",  u"sortieren",
    u"los",     u"rechercher", u"recherche", u"chercher", u"filtrer",
    u"trier",   u"pesquisar",  u"pesquisa",  u"procurar", u"cerca",
    u"trova",   u"filtra",     u"vai",       u"zoeken",   u"zoek",
    u"vinden",  u"filteren",   u"szukaj",    u"znajdź",   u"filtruj",
    u"поиск",   u"найти",      u"искать",    u"фильтр",   u"ara",
    u"bul",     u"filtrele",
};

constexpr std::u16string_view kSearchParts[] = {
    u"検索", u"絞り込", u"搜索",  u"搜尋", u"查找", u"查询",
    u"查詢", u"筛选",   u"篩選",  u"검색", u"찾기", u"필터",
    u"खोज",  u"ढूंढ",     u"फ़िल्टर", u"بحث",  u"ابحث", u"تصفية",
};

// A label in folded case, each word between spaces.
struct Label {
  explicit Label(std::string_view text) : padded(u" ") {
    // No button says more than this.
    const auto folded =
        base::i18n::FoldCase(base::UTF8ToUTF16(text.substr(0, 512)));
    for (const char16_t character : folded) {
      // Marks belong to their word, as in Hindi.
      const bool in_word = u_isalnum(character) || u_isbase(character) ||
                           u_charType(character) == U_NON_SPACING_MARK ||
                           u_charType(character) == U_COMBINING_SPACING_MARK ||
                           U16_IS_SURROGATE(character);
      if (in_word) {
        padded.push_back(character);
        ++characters;
      } else if (padded.back() != u' ') {
        padded.push_back(u' ');
      }
    }
    if (padded.back() != u' ') {
      padded.push_back(u' ');
    }
    words = std::ranges::count(padded, u' ') - 1;
  }

  bool Has(std::span<const std::u16string_view> whole,
           std::span<const std::u16string_view> parts) const {
    return std::ranges::any_of(whole,
                               [this](std::u16string_view word) {
                                 const size_t at = padded.find(word);
                                 return at != std::u16string::npos &&
                                        HasWordAt(word, at);
                               }) ||
           std::ranges::any_of(parts, [this](std::u16string_view part) {
             return padded.contains(part);
           });
  }

  std::u16string padded;
  ptrdiff_t words = 0;
  size_t characters = 0;

 private:
  bool HasWordAt(std::u16string_view word, size_t at) const {
    for (; at != std::u16string::npos; at = padded.find(word, at + 1)) {
      if (padded[at - 1] == u' ' && padded[at + word.size()] == u' ') {
        return true;
      }
    }
    return false;
  }
};

bool IsSearchLabel(std::string_view text) {
  const Label label(text);
  return label.words <= 8 && label.Has(kSearchWords, kSearchParts);
}

// Long texts only mention such a word. What a button does is short.
bool IsConsequentialLabel(std::string_view text, bool link) {
  const Label label(text);
  return label.words <= (link ? 3 : 6) &&
         label.characters <= (link ? 24 : 60) &&
         label.Has(kConsequentialWords, kConsequentialParts);
}

bool IsSubmitButton(const PageTarget& target) {
  // A button without a type counts as one for sending, also outside a form.
  return target.in_form &&
         (target.control_type == proto::FORM_CONTROL_TYPE_BUTTON_SUBMIT ||
          target.control_type == proto::FORM_CONTROL_TYPE_INPUT_SUBMIT ||
          target.control_type == proto::FORM_CONTROL_TYPE_INPUT_IMAGE);
}

bool ClickHasConsequences(const PageTarget& target) {
  const bool link = !target.link.is_empty();
  if (IsConsequentialLabel(target.label, link) ||
      IsConsequentialLabel(target.text, link)) {
    return true;
  }
  return IsSubmitButton(target) && !IsSearchLabel(target.label) &&
         !IsSearchLabel(target.text);
}

// Enter can send what is in a field, also where it usually starts a new line.
bool TypingHasConsequences(const base::DictValue& arguments,
                           const PageTarget& target) {
  const auto* text = arguments.FindString("text");
  const bool enter = arguments.FindBool("enter").value_or(false) ||
                     (text && text->find_first_of("\r\n") != std::string::npos);
  return enter &&
         target.control_type != proto::FORM_CONTROL_TYPE_INPUT_SEARCH &&
         !IsSearchLabel(target.label) && !IsSearchLabel(target.text);
}

constexpr std::string_view kLookTools[] = {
    "read_page",
    "find_on_page",
    "scroll",
    "scroll_page",
    "scroll_to",
    "wait",
    "move_mouse",
    "go_back",
    "go_forward",
    "reload_page",
    "play_media",
    "pause_media",
    "seek_media",
    "read_dialog",
    "more_tools",
    "krypton_help",
    "html_guide",
    "html_preview",
    "html_render",
    "show",
    "request_handoff",
    "save_pdf",
    "translate_page",
    "krypton_plugin_guide",
    "krypton_write_plugin",
};

}  // namespace

Step ClassifyStep(std::string_view tool,
                  const base::DictValue& arguments,
                  const PageOutline& page,
                  const PageTarget* target) {
  const Step consequential =
      page.sensitive_page ? Step::kSecret : Step::kConsequential;
  if (std::ranges::contains(kLookTools, tool)) {
    return Step::kLook;
  }
  if (tool == "capture_page") {
    return Step::kReadTab;
  }
  if (tool == "open_url") {
    return Step::kOpenSite;
  }
  if (tool == "current_tab") {
    return Step::kSeeTabs;
  }
  if (tool == "web_search") {
    return Step::kReadLinked;
  }
  if (tool == "read_url") {
    return Step::kReadAddress;
  }
  if (tool == "krypton_search_history" || tool == "krypton_search_chats") {
    return Step::kPrivateHistory;
  }
  if (const auto* operation = Organization::Find(tool)) {
    return operation->step;
  }
  if (tool == "file_upload") {
    return consequential;
  }
  if (tool == "press_key") {
    const auto* key = arguments.FindString("key");
    return key ? ClassifyKey(*key, page) : Step::kActOnPage;
  }
  if (tool == "answer_dialog") {
    return arguments.FindBool("accept").value_or(false) ? consequential
                                                        : Step::kActOnPage;
  }
  if (target) {
    if ((tool == "click" || tool == "set_checked") &&
        ClickHasConsequences(*target)) {
      return consequential;
    }
    if (tool == "type" && TypingHasConsequences(arguments, *target)) {
      return consequential;
    }
  }
  return Step::kActOnPage;
}

}  // namespace krypton_agent
