/* Generated from the WML 1.3 and WBXML tables: do not edit. */
#ifndef WAP_WML_DATA_H
#define WAP_WML_DATA_H

/* Elements (WML 1.3), grouped: tasks EL_GO..EL_NOOP, text styles
 * EL_EM..EL_SMALL */
enum {
    EL_NONE = 0,
    EL_WML,
    EL_HEAD,
    EL_TEMPLATE,
    EL_CARD,
    EL_ACCESS,
    EL_META,
    EL_GO,
    EL_PREV,
    EL_REFRESH,
    EL_NOOP,
    EL_DO,
    EL_ONEVENT,
    EL_TIMER,
    EL_SETVAR,
    EL_POSTFIELD,
    EL_P,
    EL_PRE,
    EL_BR,
    EL_TABLE,
    EL_TR,
    EL_TD,
    EL_FIELDSET,
    EL_A,
    EL_ANCHOR,
    EL_IMG,
    EL_INPUT,
    EL_SELECT,
    EL_OPTION,
    EL_OPTGROUP,
    EL_EM,
    EL_STRONG,
    EL_B,
    EL_I,
    EL_U,
    EL_BIG,
    EL_SMALL,
    EL_TEXT,                /* character data */
    EL_UNKNOWN,             /* an element WML does not define */
    EL_COUNT
};

/* Attributes (WML 1.3: 14.3.3), by name */
enum {
    AT_NONE = 0,
    AT_ACCEPT_CHARSET,
    AT_ACCESSKEY,
    AT_ALIGN,
    AT_ALT,
    AT_CACHE_CONTROL,
    AT_CLASS,
    AT_COLUMNS,
    AT_CONTENT,
    AT_DOMAIN,
    AT_EMPTYOK,
    AT_ENCTYPE,
    AT_FORMAT,
    AT_FORUA,
    AT_HEIGHT,
    AT_HREF,
    AT_HSPACE,
    AT_HTTP_EQUIV,
    AT_ID,
    AT_INAME,
    AT_IVALUE,
    AT_LABEL,
    AT_LOCALSRC,
    AT_MAXLENGTH,
    AT_METHOD,
    AT_MODE,
    AT_MULTIPLE,
    AT_NAME,
    AT_NEWCONTEXT,
    AT_ONENTERBACKWARD,
    AT_ONENTERFORWARD,
    AT_ONPICK,
    AT_ONTIMER,
    AT_OPTIONAL,
    AT_ORDERED,
    AT_PATH,
    AT_SCHEME,
    AT_SENDREFERER,
    AT_SIZE,
    AT_SRC,
    AT_TABINDEX,
    AT_TITLE,
    AT_TYPE,
    AT_VALUE,
    AT_VSPACE,
    AT_WIDTH,
    AT_XML_LANG,
    AT_XML_SPACE,
    AT_COUNT
};

/* URL-valued attributes */
#define AT_IS_URL(a) ((a) == AT_HREF || (a) == AT_SRC || (a) == AT_ONPICK || (a) == AT_ONTIMER || (a) == AT_ONENTERFORWARD || (a) == AT_ONENTERBACKWARD)
#endif

/* The tables: in the files that read WML only */
#if defined(WAP_WML_TABLES) && !defined(WAP_WML_TABLES_DONE)
#define WAP_WML_TABLES_DONE
/* Element names in enum order */
static const char wml_el_names[] =
    "wml\000head\000template\000card\000access\000meta\000go\000prev"
    "\000refresh\000noop\000do\000onevent\000timer\000setvar\000postf"
    "ield\000p\000pre\000br\000table\000tr\000td\000fieldset\000a\000"
    "anchor\000img\000input\000select\000option\000optgroup\000em\000"
    "strong\000b\000i\000u\000big\000small\000";

/* WML 1.3: 14.3.2 Tag Tokens, in enum order */
static const uint8_t wml_el_token[] = {
    63,44,59,39,35,48,43,50,54,49,40,51,60,62,33,32,27,38,31,30,29,42,28,34,
    46,47,55,53,52,41,57,36,45,61,37,56,
};

/* Attribute names in enum order */
static const char wml_at_names[] =
    "accept-charset\000accesskey\000align\000alt\000cache-control\000"
    "class\000columns\000content\000domain\000emptyok\000enctype\000f"
    "ormat\000forua\000height\000href\000hspace\000http-equiv\000id"
    "\000iname\000ivalue\000label\000localsrc\000maxlength\000method"
    "\000mode\000multiple\000name\000newcontext\000onenterbackward"
    "\000onenterforward\000onpick\000ontimer\000optional\000ordered"
    "\000path\000scheme\000sendreferer\000size\000src\000tabindex\000"
    "title\000type\000value\000vspace\000width\000xml:lang\000xml:spa"
    "ce\000";

/* The attributes each element keeps (and accesskey, tabindex), a
 * list per element in enum order, each ended by AT_NONE */
static const uint8_t wml_el_kept[] = {
    0,0,30,29,32,0,18,41,32,30,29,0,9,35,0,27,8,17,0,15,24,1,0,0,0,0,42,21,
    27,0,42,0,43,27,0,27,43,0,27,43,0,3,25,0,0,0,7,3,41,0,0,0,41,0,15,41,0,
    41,0,39,4,45,14,0,27,23,12,43,41,0,27,43,19,20,41,0,43,41,31,0,41,0,0,0,
    0,0,0,0,0,
};

/* WML 1.3: 14.3.4 Attribute Value Tokens (0x85..0xA1, "" where
 * none), then the other value prefixes of 14.3.3 */
static const char wml_values[] =
    ".com/\000.edu/\000.net/\000.org/\000accept\000bottom\000clear"
    "\000delete\000help\000http://\000http://www.\000https://\000http"
    "s://www.\000\000middle\000nowrap\000onpick\000onenterbackward"
    "\000onenterforward\000ontimer\000options\000password\000reset"
    "\000\000text\000top\000unknown\000wrap\000www.\000center\000left"
    "\000right\000no-cache\000application/vnd.wap.wmlc;charset=\000fa"
    "lse\000true\000application/x-www-form-urlencoded\000multipart/fo"
    "rm-data\000Content-Type\000Expires\000get\000post\000prev\000vnd"
    ".\000preserve\000default\000";

/* WML 1.3: 14.3.3 Attribute Start Tokens 0x05..0x64: the
 * attribute, and its value prefix (1 + its index in wml_values; 0
 * none); AT_NONE where the token is unassigned */
static const uint8_t wml_at_start[][2] = {
    { 1, 0 },
    { 3, 6 },
    { 3, 30 },
    { 3, 31 },
    { 3, 15 },
    { 3, 32 },
    { 3, 26 },
    { 4, 0 },
    { 8, 0 },
    { 0, 0 },
    { 9, 0 },
    { 10, 35 },
    { 10, 36 },
    { 12, 0 },
    { 14, 0 },
    { 16, 0 },
    { 20, 0 },
    { 19, 0 },
    { 0, 0 },
    { 21, 0 },
    { 22, 0 },
    { 23, 0 },
    { 24, 41 },
    { 24, 42 },
    { 25, 16 },
    { 25, 28 },
    { 26, 35 },
    { 26, 36 },
    { 27, 0 },
    { 28, 35 },
    { 28, 36 },
    { 31, 0 },
    { 29, 0 },
    { 30, 0 },
    { 32, 0 },
    { 33, 35 },
    { 33, 36 },
    { 35, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 36, 0 },
    { 37, 35 },
    { 37, 36 },
    { 38, 0 },
    { 39, 0 },
    { 34, 36 },
    { 34, 35 },
    { 40, 0 },
    { 41, 0 },
    { 42, 0 },
    { 42, 5 },
    { 42, 8 },
    { 42, 9 },
    { 42, 22 },
    { 42, 17 },
    { 42, 18 },
    { 42, 19 },
    { 42, 20 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 42, 21 },
    { 42, 43 },
    { 42, 23 },
    { 42, 25 },
    { 42, 44 },
    { 15, 0 },
    { 15, 10 },
    { 15, 12 },
    { 43, 0 },
    { 44, 0 },
    { 45, 0 },
    { 46, 0 },
    { 0, 0 },
    { 3, 0 },
    { 7, 0 },
    { 6, 0 },
    { 18, 0 },
    { 13, 35 },
    { 13, 36 },
    { 39, 10 },
    { 39, 12 },
    { 17, 0 },
    { 17, 39 },
    { 8, 34 },
    { 17, 40 },
    { 2, 0 },
    { 11, 0 },
    { 11, 37 },
    { 11, 38 },
    { 47, 45 },
    { 47, 46 },
    { 5, 33 },
};

#define WML_AT_START_FIRST 0x05
#define WML_AT_START_LAST  0x64
#define WML_VALUE_FIRST    0x85
#define WML_VALUE_LAST     0xA1
#define WML_VALUE_COUNT    46

/* WML 1.3: 6.2 Character Entities: XML's, then the HTML 4 names of
 * U+00A0..U+00FF in code-point order */
static const char wml_ent_xml[] =
    "quot\000amp\000apos\000lt\000gt\000";
static const uint8_t wml_ent_xml_cp[] = { 34, 38, 39, 60, 62 };
static const char wml_ent_latin1[] =
    "nbsp\000iexcl\000cent\000pound\000curren\000yen\000brvbar\000sec"
    "t\000uml\000copy\000ordf\000laquo\000not\000shy\000reg\000macr"
    "\000deg\000plusmn\000sup2\000sup3\000acute\000micro\000para\000m"
    "iddot\000cedil\000sup1\000ordm\000raquo\000frac14\000frac12\000f"
    "rac34\000iquest\000Agrave\000Aacute\000Acirc\000Atilde\000Auml"
    "\000Aring\000AElig\000Ccedil\000Egrave\000Eacute\000Ecirc\000Eum"
    "l\000Igrave\000Iacute\000Icirc\000Iuml\000ETH\000Ntilde\000Ograv"
    "e\000Oacute\000Ocirc\000Otilde\000Ouml\000times\000Oslash\000Ugr"
    "ave\000Uacute\000Ucirc\000Uuml\000Yacute\000THORN\000szlig\000ag"
    "rave\000aacute\000acirc\000atilde\000auml\000aring\000aelig\000c"
    "cedil\000egrave\000eacute\000ecirc\000euml\000igrave\000iacute"
    "\000icirc\000iuml\000eth\000ntilde\000ograve\000oacute\000ocirc"
    "\000otilde\000ouml\000divide\000oslash\000ugrave\000uacute\000uc"
    "irc\000uuml\000yacute\000thorn\000yuml\000";

#if FEATURE_HTML_ENTITIES
/* The other HTML 4 names */
static const char wml_ent_other[] =
    "Alpha\000Beta\000Chi\000Dagger\000Delta\000Epsilon\000Eta\000Gam"
    "ma\000Iota\000Kappa\000Lambda\000Mu\000Nu\000OElig\000Omega\000O"
    "micron\000Phi\000Pi\000Prime\000Psi\000Rho\000Scaron\000Sigma"
    "\000Tau\000Theta\000Upsilon\000Xi\000Yuml\000Zeta\000alefsym\000"
    "alpha\000and\000ang\000asymp\000bdquo\000beta\000bull\000cap\000"
    "chi\000circ\000clubs\000cong\000crarr\000cup\000dArr\000dagger"
    "\000darr\000delta\000diams\000empty\000emsp\000ensp\000epsilon"
    "\000equiv\000eta\000euro\000exist\000fnof\000forall\000frasl\000"
    "gamma\000ge\000hArr\000harr\000hearts\000hellip\000image\000infi"
    "n\000int\000iota\000isin\000kappa\000lArr\000lambda\000lang\000l"
    "arr\000lceil\000ldquo\000le\000lfloor\000lowast\000loz\000lrm"
    "\000lsaquo\000lsquo\000mdash\000minus\000mu\000nabla\000ndash"
    "\000ne\000ni\000notin\000nsub\000nu\000oelig\000oline\000omega"
    "\000omicron\000oplus\000or\000otimes\000part\000permil\000perp"
    "\000phi\000pi\000piv\000prime\000prod\000prop\000psi\000rArr\000"
    "radic\000rang\000rarr\000rceil\000rdquo\000real\000rfloor\000rho"
    "\000rlm\000rsaquo\000rsquo\000sbquo\000scaron\000sdot\000sigma"
    "\000sigmaf\000sim\000spades\000sub\000sube\000sum\000sup\000supe"
    "\000tau\000there4\000theta\000thetasym\000thinsp\000tilde\000tra"
    "de\000uArr\000uarr\000upsih\000upsilon\000weierp\000xi\000zeta"
    "\000zwj\000zwnj\000";
static const uint16_t wml_ent_other_cp[] = {
    913,914,935,8225,916,917,919,915,921,922,923,924,925,338,937,927,934,
    928,8243,936,929,352,931,932,920,933,926,376,918,8501,945,8743,8736,
    8776,8222,946,8226,8745,967,710,9827,8773,8629,8746,8659,8224,8595,948,
    9830,8709,8195,8194,949,8801,951,8364,8707,402,8704,8260,947,8805,8660,
    8596,9829,8230,8465,8734,8747,953,8712,954,8656,955,9001,8592,8968,8220,
    8804,8970,8727,9674,8206,8249,8216,8212,8722,956,8711,8211,8800,8715,
    8713,8836,957,339,8254,969,959,8853,8744,8855,8706,8240,8869,966,960,
    982,8242,8719,8733,968,8658,8730,9002,8594,8969,8221,8476,8971,961,8207,
    8250,8217,8218,353,8901,963,962,8764,9824,8834,8838,8721,8835,8839,964,
    8756,952,977,8201,732,8482,8657,8593,978,965,8472,958,950,8205,8204,
};
#endif

#endif /* WAP_WML_TABLES */
