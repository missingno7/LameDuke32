#include "game_engine.h"

namespace lameduke
{
/* GAMEDEF: the CON script compiler (loadefs/parsecommand -> script[] of 60-keyword bytecode) and interpreter (execute/parse/move) for actors.
   Earliest known form of 3D Realms' CON language (Todd Replogle; Duke Nukem 3D 1.5 GAMEDEF.C, 1996, is its descendant: 49 of LameDuke's 60 keyword slots keep number and role there, 45 with the same keyword).
   Lexer helpers ispecial/isaltok/getlabel/keyword are byte-identical to the 1996 text; the rest is BINARY_DERIVED with Duke 1.5 semantics. */

#include "gamedef.h"
#include "ld_compat.h"
#include "ld_actor_state.h"

/* Type identity belongs to the compiler, never to an address-range scan.
 * Keep word metadata across recompiles: the original leaves the unused tail
 * and discarded scratch words intact. Only actual stores replace their type. */
static ld_con_metadata con_metadata;
static const ld_con_value con_scalar = {LD_CON_SCALAR, 0};
static int32_t *label_payloads;

static uint32_t emission_index(ld_con_ref ref, unsigned words)
{
    if (!ld_con_ref_fits(ref, words))
        ld_fatal("CON word/reference is outside the script buffer");
    return ref - 1;
}

static ld_con_value con_reference(ld_con_ref target)
{
    ld_con_value value = {LD_CON_SCRIPT_REFERENCE, emission_index(target, 0)};
    return value;
}

static int32_t con_emitted_word(ld_con_ref word)
{
    return script[emission_index(word, 1)];
}

static ld_con_value con_word_type(ld_con_ref word)
{
    return con_metadata.words[emission_index(word, 1)];
}

static void con_store(ld_con_ref word, int32_t value, ld_con_value type)
{
    uint32_t index = emission_index(word, 1);
    con_metadata.words[index] = type;
    script[index] = value;
}

static void con_copy(ld_con_ref word, ld_con_ref source)
{
    con_store(word, con_emitted_word(source), con_word_type(source));
}

/* Project historical reference bits only when a reference becomes a word. */
static int32_t con_reference_bits(ld_con_ref target)
{
    return (int32_t)ld_con_reference_bits(emission_index(target, 0));
}

static void con_store_reference(ld_con_ref word, ld_con_ref target)
{
    con_store(word, con_reference_bits(target), con_reference(target));
}

static void con_label(uint32_t index, int32_t value, ld_con_value type)
{
    if (index >= LD_CON_LABELS) ld_fatal("too many CON labels");
    con_metadata.labels[index] = type;
    label_payloads[index] = type.kind == LD_CON_SCRIPT_REFERENCE ? (int32_t)(type.value + 1) : value;
}

static int32_t con_label_bits(uint32_t index)
{
    if (index >= LD_CON_LABELS) ld_fatal("invalid CON label index");
    if (con_metadata.labels[index].kind == LD_CON_SCRIPT_REFERENCE)
        return con_reference_bits((ld_con_ref)label_payloads[index]);
    return label_payloads[index];
}

static void con_label_word(ld_con_ref word, uint32_t index)
{
    int32_t bits = con_label_bits(index);
    con_store(word, bits, con_metadata.labels[index]);
}
const ld_con_metadata *ld_con_compiled_metadata(void) { return &con_metadata; }
int ld_con_observe_script_word(uint32_t index, ld_con_value *out)
{
    if (index >= LD_CON_SCRIPT_WORDS) return LD_CON_OBSERVATION_INVALID;
    return ld_con_observe(con_metadata.words[index], (uint32_t)script[index],
                          ld_con_reference_base(), sizeof(*script), out);
}
static void con_check_metadata(void)
{
    for (uint32_t i=0; i<LD_CON_SCRIPT_WORDS; ++i) {
        ld_con_value observation;
        if (ld_con_observe_script_word(i, &observation) == LD_CON_OBSERVATION_INVALID) {
            LOG_F(ERROR, "CON metadata mismatch at script word %u", (uint32_t)i);
            ld_fatal("CON compiler value/reference metadata is inconsistent");
        }
    }
}

char *keyw[NUMKEYWORDS] = {
    "end", "actor", "addbatteryammo", "ifrnd", "enda",
    "ifcansee", "ifhitweapon", "action", "ifpdistl", "ifpdistg",
    "else", "strength", "break", "shoot", "addscore",
    "sound", "fall", "state", "ends", "define",
    "//", "nuke", "killit", "addweapon", "weapon",
    "addhealth", "ifdead", "ifsquished", "cactor", "{",
    "}", "spawn", "move", "ifwasweapon", "ifaction",
    "ifactioncount", "resetactioncount", "debris", "ifskill", "/*",
    "cstat", "ifmove", "resetplayer", "ifonwater", "ifinwater",
    "ifplayersweapon", "ifmovecount", "resetmovecount", "addinventory", "addammo",
    "hitradius", "ifp", "addrammo", "sink", "music",
    "include", "ifstrength", "blood", "guts", "ifspawnedby"
};

/* Compiler and interpreter state, this unit's _BSS (2:b1df0-b1dff); slots come from gamedef.h. */
char *last_used_text;
short line_number, total_lines;
char parsing_state;
signed char brace_depth;
unsigned char checking_ifelse;
short cached_cansee, hit_sprite;
extern struct user_defs ud;         /* the 21-byte USERDEFS.TMP block defined by GLOBAL */

/* dataown: one object, one name. Code uses the fields of GLOBAL's settings block ud directly; the unused
   externs disable_armor and facing_sprite in gamedef.h only keep this unit's symbol slots (docs/BSS_LAYOUT.md). */

/* Angle step from a toward na (Build 2048-unit circle), shifted right by shift. Later Duke: getincangle(a,na). */
short getincangle(short a, short na, short shift)
{
    a &= 2047;
    na &= 2047;

    if (klabs(a - na) < 1024)
        return (na - a) >> shift;
    return (((a + 1024) & 2047) - na) >> shift;
}

/* True if c ends a label (LF, space, CR); LF advances line_number. */
char ispecial(char c)
{
    if (c == '\n') {
        line_number++;
        return 1;
    }
    if (c == ' ' || c == '\r')
        return 1;
    return 0;
}

#define TOKEN_CHAR(c) (isalnum(c) || (c) == '{' || (c) == '}' || (c) == '/' \
    || (c) == '*' || (c) == '-' || (c) == '_' || (c) == '.')

/* True if c may appear in a CON token (isalnum or { } / * - _ .). */
char isaltok(char c)
{
    return TOKEN_CHAR(c);
}

/* Read the next label into label+(labelcnt<<6); the slot becomes permanent only if the caller increments labelcnt. */
void getlabel(void)
{
    int32_t i;

    if ((uint32_t)labelcnt >= LD_CON_LABELS) ld_fatal("too many CON labels");
    while (!isalnum(*textptr)) {
        if (*textptr == '\n')
            line_number++;
        textptr++;
        if (*textptr == 0)
            return;
    }

    i = 0;
    while (!ispecial(*textptr))
        label[(labelcnt << 6) + i++] = *textptr++;
    label[(labelcnt << 6) + i] = 0;
}

/* Peek the next token and return its keyword number (-1 = not a keyword, 0 = end of text). */
int32_t keyword(void)
{
    int32_t i;
    char *p;

    p = textptr;
    while (!isaltok(*p)) {
        p++;
        if (*p == 0)
            return 0;
    }

    i = 0;
    while (isaltok(*p)) {
        tempbuf[i] = *p++;
        i++;
    }
    tempbuf[i] = 0;

    for (i = 0; i < NUMKEYWORDS; i++)
        if (strcmp(tempbuf, keyw[i]) == 0)
            return i;
    return -1;
}

/* Translate the next word: emit keyword number (or label value) at ld_con_emission and return it; -1 on EOF or undefined symbol. */
int32_t transword(void)
{
    int32_t l, i;
    char c;

    while (!(c = *textptr, TOKEN_CHAR(c))) {
        if (*textptr == '\n')
            line_number++;
        if (*textptr == 0)
            return -1;
        textptr++;
    }

    l = 0;
    while ((c = textptr[l], TOKEN_CHAR(c))) {
        tempbuf[l] = textptr[l];
        l++;
    }
    tempbuf[l] = 0;

    for (i = 0; i < NUMKEYWORDS; i++)
        if (strcmp(tempbuf, keyw[i]) == 0) {
            con_store(ld_con_emission, i, con_scalar);
            textptr += l;
            ld_con_emission++;
            return i;
        }

    for (i = 0; i < labelcnt; i++)
        if (strcmp(tempbuf, label + (i << 6)) == 0) {
            con_label_word(ld_con_emission, i);
            textptr += l;
            ld_con_emission++;
            return con_label_bits(i);
        }

    textptr += l;
    LOG_F(ERROR, "  * ERROR!(L%d) Symbol '%s' is undefined.", (int32_t)line_number, tempbuf);
    error++;
    return -1;
}

/* Translate a numeric operand (label value or decimal literal) into script[]. */
void transnum(void)
{
    int32_t i, l;
    char c;

    while (!(c = *textptr, TOKEN_CHAR(c))) {
        if (*textptr == '\n')
            line_number++;
        textptr++;
        if (*textptr == 0)
            return;
    }

    l = 0;
    while ((c = textptr[l], TOKEN_CHAR(c))) {
        tempbuf[l] = textptr[l];
        l++;
    }
    tempbuf[l] = 0;

    for (i = 0; i < labelcnt; i++)
        if (strcmp(tempbuf, label + (i << 6)) == 0) {
            con_label_word(ld_con_emission++, i);
            textptr += l;
            return;
        }

    if (!isdigit(*textptr) && *textptr != '-') {
        LOG_F(ERROR, "  * ERROR!(L%d) Paramater '%s' is undefined.", (int32_t)line_number, tempbuf);
        error++;
        textptr += l;
        return;
    }

    con_store(ld_con_emission, atoi(textptr), con_scalar);
    ld_con_emission++;
    textptr += l;
}

#define CURRENT_LABEL (label + (labelcnt << 6))

/* Each operand is first emitted in the flags slot, as in the original.
 * Preserve those stores and combine the 32-bit values and their provenance. */
static void con_emit_flags(void)
{
    uint32_t bits = 0;
    ld_con_value type = con_scalar;
    while (keyword() == -1) {
        transnum();
        ld_con_emission--;
        uint32_t operand = (uint32_t)con_emitted_word(ld_con_emission);
        type = ld_con_or(type, bits, con_word_type(ld_con_emission), operand);
        bits |= operand;
    }
    con_store(ld_con_emission++, (int32_t)bits, type);
}

/* Compile one CON command into script[]. Returns 1 to end the enclosing loop (end, '}', EOF or too many errors). */
char parsecommand(void)
{
    /* Compiler-steered: preserve the local allocation around the filename loops. */
    int32_t i, k, j;
    ld_con_ref fixup;
    char *origtptr, temp_ifelse_check;
    short tw, temp_line_number;
    int fp;

    if (error + warning > 12)
        return 1;
    if (*textptr == 0 || textptr[1] == 0)
        return 1;

    tw = (short)transword();
    switch (tw) {
    case CON_BLOCKCOMMENT:
        ld_con_emission--;
        do {
            textptr++;
            j = line_number;
            if (*textptr == '\n')
                line_number++;
            if (*textptr == 0) {
                LOG_F(ERROR, "  * ERROR!(L%d) Found '/*' with no '*/'.", j);
                error++;
                return 0;
            }
        } while (*textptr != '*' || textptr[1] != '/');
        textptr += 2;
        return 0;

    case CON_STATE:
        if (!ld_con_compiling_actor && !parsing_state) {
            getlabel();
            ld_con_emission--;
            con_label(labelcnt, 0, con_reference(ld_con_emission));
            labelcnt++;
            parsing_state = 1;
            return 0;
        }
        getlabel();
        for (i = 0; i < labelcnt; i++) {
            if (!strcmp(label + (i << 6), CURRENT_LABEL)) {
                con_label_word(ld_con_emission, i);
                break;
            }
        }
        if (i == labelcnt) {
            LOG_F(ERROR, "  * ERROR!(L%d) State '%s' not found.", (int32_t)line_number, CURRENT_LABEL);
            error++;
        }
        ld_con_emission++;
        return 0;

    case CON_SOUND:
        getlabel();
        for (i = 0; i < 38; i++) {
            if (!strcmp(sound_names[i], CURRENT_LABEL)) {
                con_store(ld_con_emission++, i, con_scalar);
                return 0;
            }
        }
        if (i == 38) {      /* oracle 1:2f136 cmp ecx,0x26 (asset worker 2026-11-27) */
            LOG_F(ERROR, "  * ERROR!(L%d) Sound '%s' not found.", (int32_t)line_number, CURRENT_LABEL);
            error++;
        }
        return 0;

    case CON_ENDS:
        if (!parsing_state) {
            LOG_F(ERROR, "  * ERROR!(L%d) Found 'ends' with no 'state'.", (int32_t)line_number);
            error++;
            break;
        }
        parsing_state = 0;
        break;

    case CON_DEFINE:
        getlabel();
        for (i = 0; i < labelcnt; i++) {
            if (!strcmp(CURRENT_LABEL, label + (i << 6))) {
                warning++;
                LOG_F(WARNING, "  * WARNING.(L%d) Dupiclate definition '%s' ignored.",
                    (int32_t)line_number, CURRENT_LABEL);
                break;
            }
        }
        transnum();
        if (i == labelcnt)
            con_label(labelcnt++, con_emitted_word(ld_con_emission - 1), con_word_type(ld_con_emission - 1));
        ld_con_emission -= 2;
        return 0;

    case CON_END:
        ld_con_emission--;
        con_store(ld_con_emission, INT32_MIN, con_scalar);
        return 1;

    case CON_MOVE:
        if (ld_con_compiling_actor || parsing_state) {
            transnum();
            con_emit_flags();
            break;
        }
        ld_con_emission--;
        getlabel();
        for (i = 0; i < labelcnt; i++) {
            if (!strcmp(CURRENT_LABEL, label + (i << 6))) {
                warning++;
                LOG_F(WARNING, "  * WARNING.(L%d) Dupiclate move '%s' ignored.",
                    (int32_t)line_number, CURRENT_LABEL);
                break;
            }
        }
        if (i == labelcnt)
            con_label(labelcnt++, 0, con_reference(ld_con_emission));
        for (i = 0; i < 2; i++) {
            if (keyword() >= 0)
                break;
            transnum();
        }
        for (k = i; k < 2; k++)
            con_store(ld_con_emission++, 0, con_scalar);
        return 0;

    case CON_MUSIC:
        ld_con_emission--;
        transnum();
        k = con_emitted_word(--ld_con_emission) - 1;
        /* Compiler-steered: test the final filename index before advancing it. */
        if (k >= 0) {
            for (j = 0; ; j++) {
                if (keyword() != -1)
                    break;
                while (!isaltok(*textptr)) {
                    if (*textptr == '\n')
                        line_number++;
                    if (*++textptr == 0)
                        break;
                }
                i = 0;
                while (isaltok(textptr[i])) {
                    music_fn[k][j][i] = textptr[i];
                    i++;
                }
                textptr += i;
                music_fn[k][j][i] = 0;
                if (j > 8)
                    break;
            }
            for (i = 9; i > j; i--)
                strcpy(music_fn[k][i], music_fn[k][j]);
        } else {
            for (j = 0; ; j++) {
                if (keyword() != -1)
                    break;
                while (!isaltok(*textptr)) {
                    if (*textptr == '\n')
                        line_number++;
                    if (*++textptr == 0)
                        break;
                }
                i = 0;
                while (isaltok(textptr[i])) {
                    env_music_fn[j][i] = textptr[i];
                    i++;
                }
                textptr += i;
                if (j > 8)
                    break;
            }
            for (i = 9; i > j; i--)
                strcpy(env_music_fn[i], env_music_fn[j]);
        }
        return 0;

    case CON_INCLUDE:
        ld_con_emission--;
        while (!isaltok(*textptr)) {
            if (*textptr == '\n')
                line_number++;
            if (*++textptr == 0)
                break;
        }
        j = 0;
        while (isaltok(*textptr))
            tempbuf[j++] = *textptr++;
        tempbuf[j] = 0;
        LOG_F(INFO, "    Loading include file %s", tempbuf);
        fp = ld_open(tempbuf, O_BINARY | O_RDWR, S_IREAD);
        {
            auto const length = buildvfs_length(fp);
            if (length < 0 || length >= INT32_MAX)
                ld_fatal("Cannot read CON include");
            j = static_cast<int32_t>(length);
        }
        temp_line_number = line_number;
        temp_ifelse_check = checking_ifelse;
        checking_ifelse = 0;
        origtptr = textptr;
        textptr = bootleg_cache_alloc(j);
        textptr[j] = 0;
        if (!textptr) {
            LOG_F(ERROR, "  * ERROR! Not enough memory.");
            exit(0);
        }
        read(fp, textptr, j);
        close(fp);
        while (!parsecommand())
            ;
        total_lines += line_number;
        textptr = origtptr;
        line_number = temp_line_number;
        checking_ifelse = temp_ifelse_check;
        bootleg_cache_pop();
        return 0;

    case CON_ACTION:
        if (ld_con_compiling_actor || parsing_state) {
            transnum();
            return 0;
        }
        ld_con_emission--;
        getlabel();
        for (i = 0; i < labelcnt; i++) {
            if (!strcmp(CURRENT_LABEL, label + (i << 6))) {
                warning++;
                LOG_F(WARNING, "  * WARNING.(L%d) Dupiclate action '%s' ignored.",
                    (int32_t)line_number, CURRENT_LABEL);
                break;
            }
        }
        if (i == labelcnt)
            con_label(labelcnt++, 0, con_reference(ld_con_emission));
        for (i = 0; i < 5; i++) {
            if (keyword() >= 0)
                break;
            transnum();
        }
        for (k = i; k < 5; k++)
            con_store(ld_con_emission++, 0, con_scalar);
        return 0;

    case CON_ACTOR:
        if (parsing_state) {
            LOG_F(ERROR, "  * ERROR!(L%d) Found 'actor' within 'state'.", (int32_t)line_number);
            error++;
        }
        if (ld_con_compiling_actor) {
            LOG_F(ERROR, "  * ERROR!(L%d) Found 'actor' within 'actor'.", (int32_t)line_number);
            error++;
        }
        ld_con_emission--;
        ld_con_compiling_actor = ld_con_emission;
        brace_depth = 0;
        transnum();
        ld_con_emission--;
        if ((uint32_t)con_emitted_word(ld_con_emission) >= LD_CON_ACTOR_TILES)
            ld_fatal("CON actor tile is outside the tile table");
        if (!ld_con_ref_fits(ld_con_compiling_actor, 4))
            ld_fatal("CON actor header is outside the script buffer");
        ld_con_actor_roots[con_emitted_word(ld_con_emission)] = ld_con_compiling_actor;
        for (j = 0; j < 4; j++)
            con_store(ld_con_compiling_actor + j, 0, con_scalar);
        for (i = 0; i < 4; i++) {
            if (i == 3) {
                con_emit_flags();
                break;
            }
            if (keyword() >= 0) {
                ld_con_emission += 4 - i;
                break;
            }
            transnum();
            con_copy(ld_con_compiling_actor + i, ld_con_emission-1);
        }
        checking_ifelse = 0;
        return 0;

    case CON_HITRADIUS:
        transnum();
        /* Fall through. */
    case CON_ADDBATTERYAMMO: case CON_STRENGTH: case CON_SHOOT: case CON_ADDSCORE:
    case CON_ADDWEAPON: case CON_WEAPON: case CON_ADDHEALTH: case CON_CACTOR:
    case CON_SPAWN: case CON_DEBRIS: case CON_CSTAT: case CON_ADDINVENTORY:
    case CON_ADDAMMO: case CON_ADDRAMMO: case CON_BLOOD:
        transnum();
        return 0;

    case CON_ELSE:
        if (checking_ifelse) {
            checking_ifelse--;
            fixup = ld_con_emission;
            ld_con_emission++;
            parsecommand();
            con_store_reference(fixup, ld_con_emission);
        } else {
            ld_con_emission--;
            warning++;
            LOG_F(WARNING, "  * WARNING.(L%d) Found 'else' with no 'if', ignored.", (int32_t)line_number);
        }
        return 0;

    case CON_IFRND: case CON_IFPDISTL: case CON_IFPDISTG: case CON_IFWASWEAPON:
    case CON_IFACTION: case CON_IFACTIONCOUNT: case CON_IFSKILL: case CON_IFMOVE:
    case CON_IFPLAYERSWEAPON: case CON_IFMOVECOUNT: case CON_IFSTRENGTH:
    case CON_IFSPAWNEDBY:
        transnum();
        /* Fall through. */
    case CON_IFCANSEE: case CON_IFHITWEAPON: case CON_IFDEAD: case CON_IFSQUISHED:
    case CON_IFONWATER: case CON_IFINWATER: case CON_IFP:
        if (tw == CON_IFP)
            con_emit_flags();
        fixup = ld_con_emission;
        ld_con_emission++;
        {
            int32_t nextword;
            do {
                nextword = keyword();
                if (nextword == CON_LINECOMMENT || nextword == CON_BLOCKCOMMENT)
                    parsecommand();
            } while (nextword == CON_LINECOMMENT || nextword == CON_BLOCKCOMMENT);
        }
        parsecommand();
        con_store_reference(fixup, ld_con_emission);
        checking_ifelse++;
        return 0;

    case CON_LBRACE:
        brace_depth++;
        while (!parsecommand())
            ;
        return 0;

    case CON_RBRACE:
        brace_depth--;
        return 1;

    case CON_LINECOMMENT:
        ld_con_emission--;
        while (*textptr != '\n')
            textptr++;
        line_number++;
        return 0;

    case CON_ENDA:
        if (!ld_con_compiling_actor) {
            LOG_F(ERROR, "  * ERROR!(L%d) Found 'aend' without defining 'actor'.", (int32_t)line_number);
            error++;
            break;
        }
        if (brace_depth > 0) {
            LOG_F(ERROR, "  * ERROR!(L%d) Found more '{' than '}' before 'aend'.", (int32_t)line_number);
            error++;
        }
        if (brace_depth < 0) {
            LOG_F(ERROR, "  * ERROR!(L%d) Found more '}' than '{' before 'aend'.", (int32_t)line_number);
            error++;
            break;
        }
        ld_con_compiling_actor = LD_CON_NULL;
        break;

    case -1:
    default:
        break;
    }
    return 0;
}

/* Single compile pass over the loaded text. */
void passone(void)
{
    while (!parsecommand())
        ;
}

/* Load and compile GAME.CON and its includes. Word zero holds the end reference. */
void loadefs(void)
{
    int fp;
    int32_t fs;

    fp = ld_open("game.con", O_BINARY | O_RDWR, S_IREAD);
    if (fp >= 0) {
        LOG_F(INFO, "Loading script...");
        auto const length = buildvfs_length(fp);
        if (length < 2 || length >= INT32_MAX)
            ld_fatal("Invalid GAME.CON length");
        fs = static_cast<int32_t>(length);
        textptr = bootleg_cache_alloc(fs);
        label = bootleg_cache_alloc(MAXLABELS * LABELSIZE);
        label_payloads = reinterpret_cast<int32_t *>(bootleg_cache_alloc(MAXLABELS * sizeof(*label_payloads)));
        if (!label_payloads || !label) {
            LOG_F(ERROR, "  * ERROR! Not enough memory.");
            exit(0);
        }
        read(fp, textptr, fs);
        close(fp);
        last_used_text = textptr + fs - 2;
        *last_used_text = 0;
        LOG_F(INFO, "    Compiling...");
        memset(ld_con_actor_roots, 0, sizeof(ld_con_actor_roots));
        memset(con_metadata.labels, 0, sizeof(con_metadata.labels));
        labelcnt = 0;
        ld_con_emission = 2; /* Begin at word 1. Word 0 holds the final cursor. */
        warning = 0;
        error = 0;
        line_number = 1;
        total_lines = 0;
        passone();
        con_store_reference(1, ld_con_emission);
        con_check_metadata();

        LOG_F(INFO, "  * Found %d warning(s) and %d error(s).", (int32_t)warning, (int32_t)error);
        bootleg_cache_pop();
        bootleg_cache_pop();
        bootleg_cache_pop();
        if (!error && warning) {
            LOG_F(WARNING, "  * Press any key to ignore, or ESC to exit.");
            if (ld_getch() < ' ')
                exit(0);
        }
        if (error)
            exit(0);
        total_lines += line_number;
        LOG_F(INFO, "    Total Lines:%d.", (int32_t)total_lines);
        LOG_F(INFO, "    Code Size:%d bytes.", ((int32_t)emission_index(ld_con_emission, 0) - 1) * (int32_t)sizeof(*script));
    }
}

/* Pick the most open of angs evenly spaced headings around sprite i (longest hitscan). */
short furthestangle(short i, short angs)
{
    short j, hitwall, hitsect, furthest_angle, angincs;
    int32_t hx, hy, hz, d, greatestd;

    angincs = 2048 / angs;
    greatestd = INT32_MIN;
    for (j = 0; j < 2048; j += angincs) {
        hitscan(sprite[i].x, sprite[i].y, sprite[i].z - (8 << 8),
            sprite[i].sectnum, engineGetSineTable()[(j + 512) & 2047], engineGetSineTable()[j & 2047], 0,
            &hitsect, &hitwall, &hitsect, &hx, &hy, &hz);
        d = klabs(hx - sprite[i].x) + klabs(hy - sprite[i].y);
        if (d > greatestd) {
            greatestd = d;
            furthest_angle = j;
        }
    }
    return furthest_angle;
}

#define SLOW_TO_STOP 1
#define FACE_PLAYER 2
#define FACE_EXIT 4
#define GET_H 8
#define GET_V 16
#define HOVER 32
#define STICK_TO_CEILING 64
#define FACE_TO_PLAYER 128
#define RHR 256
#define ON_OWNER 512
#define STICK_TO_FLOOR 1024

/* Apply sprite i's CON move and hitag move flags (Duke 1.5 move()). */
void move_actor(short i, short p, int32_t x)
{
    /* Compiler-steered: the two byte tests and the height temporary's scope select the original stack layout. */
    unsigned short flags;
    int32_t height;
    const int32_t *moveptr;

    flags = sprite[i].hitag;
    if (!flags || !(moveptr = ld_actor_script_span(i, ACTOR_MOVE_PTR, LD_ACTOR_MOVE_WORDS)))
        return;

    /* The cell tag resolves the full record. Its velocities are numbers. */
    LD_ACTOR_MODIFY(hittype[i][ACTOR_MOVE_COUNT])++;
    if (((unsigned char *)&flags)[1] & (ON_OWNER >> 8)) {
        if (sprite[i].owner >= 0 && sprite[sprite[i].owner].statnum == STAT_ACTOR) {
            sprite[i].x = sprite[sprite[i].owner].x;
            sprite[i].y = sprite[sprite[i].owner].y;
            sprite[i].z = sprite[sprite[i].owner].z;
        }
    }
    if (flags & SLOW_TO_STOP)
        sprite[i].xvel >>= 1;
    if (flags & FACE_PLAYER)
        sprite[i].ang = getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y);
    if (flags & GET_H)
        sprite[i].xvel += (moveptr[0] - sprite[i].xvel) >> 1;
    if (flags & GET_V)
        sprite[i].zvel += ((moveptr[1] << 4) - sprite[i].zvel) >> 1;
    if (flags & HOVER) {
        if ((height = sprite[i].z + 8192) < sector[sprite[i].sectnum].floorz)
            sprite[i].zvel += moveptr[1] << 4;
        else if (height > sector[sprite[i].sectnum].floorz)
            sprite[i].zvel -= moveptr[1] << 4;
    }
    if (((unsigned char *)&flags)[0] & STICK_TO_CEILING)
        sprite[i].z = sector[sprite[i].sectnum].ceilingz + 2048;
    if (flags & STICK_TO_FLOOR)
        sprite[i].z = sector[sprite[i].sectnum].floorz - 2048;
    if (flags & FACE_TO_PLAYER) {
        sprite[i].ang += getincangle(sprite[i].ang,
            getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y), 1);
    }
    if (sprite[i].xvel | sprite[i].zvel) {
        if (!ssp(i, 1) && (flags & RHR) && (sector[sprite[i].sectnum].lotag & 32767) != 1) {
            sprite[i].ang += 256;
            ssp(i, 1);
        }
    }
}

static uint32_t instruction_index(uint32_t offset, const char *diagnostic)
{
    if (!ld_con_ref_fits(ld_con_instruction, offset + 1))
        ld_fatal(diagnostic);
    return ld_con_instruction - 1 + offset;
}

static int32_t instruction_opcode(void)
{
    return script[instruction_index(0, "CON instruction is outside the script buffer")];
}

/* A numeric operand is the signed 32-bit word, including the historical
 * value of any reference or expression emitted in that position. */
static int32_t instruction_number(uint32_t offset)
{
    return script[instruction_index(offset, "CON numeric operand is outside the script buffer")];
}

static int32_t next_instruction_number(void)
{
    int32_t word = instruction_number(0);
    ++ld_con_instruction;
    return word;
}

/* Compiler consistency checks verify the bits. Control flow uses the tag. */
static ld_con_ref jump_target(const char *missing_operand, const char *invalid_target)
{
    ld_con_value target = con_metadata.words[instruction_index(1, missing_operand)];
    if (target.kind != LD_CON_SCRIPT_REFERENCE || target.value >= LD_CON_SCRIPT_WORDS)
        ld_fatal(invalid_target);
    return target.value + 1;
}

static ld_con_ref branch_target(void)
{
    return jump_target("CON branch operand is outside the script buffer",
                       "CON branch operand does not identify a script instruction");
}

/* The cursor is on the opcode or its numeric operand. The next word tags
 * the false branch. An else opcode carries its own branch past the body. */
static void parse_if(short i, short p, int32_t x, int condition)
{
    ld_con_ref otherwise = branch_target();
    if (condition) {
        ld_con_instruction += 2;
        parse(i, p, x);
    } else {
        ld_con_instruction = otherwise;
        if (instruction_opcode() == CON_ELSE) {
            (void)branch_target();
            ld_con_instruction += 2;
            parse(i, p, x);
        }
    }
}

#define APLAYER 283
#define SCRAP1 235
#define BLOOD 488

/* Run one CON instruction for actor i (player p at distance x); nonzero ends the current block. */
char parse(short i, short p, int32_t x)
{
    /* Compiler-steered declaration order also affects the inlined interpreter. */
    int32_t j, value, speed;

    if (killit_flag)
        return 1;

#define PARSE_IF(condition) parse_if(i, p, x, (condition))
#define CON_NEXT() break
#define CON_STOP() return 1
/* Shared opcode bodies. The caller supplies its continuation and exit. */
switch (instruction_opcode()) {
case CON_IFRND:
    ld_con_instruction++;
    PARSE_IF((krand() >> 8) >= 255 - instruction_number(0));
    CON_NEXT();

case CON_IFCANSEE:
    if (cached_cansee == -1) {
        j = getincangle(sprite[i].ang,
            getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y), 0);
        if (j > -128 && j < 128)
            cached_cansee = cansee(sprite[i].x, sprite[i].y,
                sprite[i].z - (sprite[i].yrepeat << 7), sprite[i].sectnum,
                ps[p].posx, ps[p].posy, ps[p].posz - (16 << 8), ps[p].cursectnum);
        else
            cached_cansee = 0;
    }
    PARSE_IF(cached_cansee);
    CON_NEXT();

case CON_IFHITWEAPON:
    j = ifhitbyweapon(i);
    hit_sprite = j >= 0 ? j : -1;
    PARSE_IF(j >= 0);
    CON_NEXT();

case CON_IFSQUISHED:
    PARSE_IF(ifsquished(i, p) >= 0);
    CON_NEXT();

case CON_IFDEAD:
    /* Players reach the CON death threshold at zero health. */
    if (sprite[i].picnum == APLAYER) {
        j = ps[sprite[i].yvel].health;
        j--;
    } else {
        int32_t health = sprite[i].extra;
        j = health;
    }
    PARSE_IF(j < 0);
    CON_NEXT();

case CON_ACTION:
    LD_ACTOR_SCALAR(hittype[i][ACTOR_ACTION_COUNT]) = 0;
    LD_ACTOR_SCALAR(hittype[i][ACTOR_ACTION_FRAME]) = 0;
    ld_con_instruction++;
    /* Preserve the operand's bits and tag. Actor reads resolve its span. */
    LD_ACTOR_SCRIPT(hittype[i][ACTOR_ACTION_PTR],
                   instruction_index(0, "CON action operand is outside the script buffer"));
    ld_con_instruction++;
    CON_NEXT();

case CON_IFPDISTL:
    ld_con_instruction++;
    PARSE_IF(x < instruction_number(0));
    CON_NEXT();

case CON_IFPDISTG:
    ld_con_instruction++;
    PARSE_IF(x > instruction_number(0));
    CON_NEXT();

case CON_ELSE:
    ld_con_instruction = branch_target();
    CON_NEXT();

case CON_STRENGTH:
    ld_con_instruction++;
    if (sprite[i].picnum == APLAYER)
        ps[sprite[i].yvel].health = instruction_number(0);
    else
        sprite[i].extra = instruction_number(0);
    ld_con_instruction++;
    CON_NEXT();

case CON_CACTOR:
    ld_con_instruction++;
    sprite[i].picnum = next_instruction_number();
    CON_NEXT();

case CON_SHOOT:
    ld_con_instruction++;
    shoot(i, instruction_number(0), 0);
    ld_con_instruction++;
    CON_NEXT();

case CON_ADDSCORE:
    ld_con_instruction++;
    ps[p].score += instruction_number(0);
    ld_con_instruction++;
    CON_NEXT();

case CON_SOUND:
    ld_con_instruction++;
    spritesound((short)instruction_number(0), i);
    ld_con_instruction++;
    CON_NEXT();

case CON_FALL:
    ld_con_instruction++;
    if (sprite[i].z < sector[sprite[i].sectnum].floorz) {
        if (sprite[i].zvel < 2048)
            sprite[i].zvel += 256;
        sprite[i].z += sprite[i].zvel;
    } else {
        sprite[i].zvel = 0;
        sprite[i].z = sector[sprite[i].sectnum].floorz;
    }
    CON_NEXT();

case CON_RBRACE:
    ld_con_instruction++;
    CON_STOP();

case CON_ADDBATTERYAMMO:
    ld_con_instruction++;
    ps[p].ammo_bat_amount += instruction_number(0);
    ld_con_instruction++;
    CON_NEXT();

case CON_NUKE:
    ld_con_instruction++;
    /* Stage the Y and Z arguments in the interpreter scratch values. */
    j = sprite[i].y;
    value = sprite[i].z;
    nuke(sprite[i].x, j, value, i);
    CON_NEXT();

case CON_KILLIT:
    killit_flag = 1;
    ld_con_instruction++;
    CON_NEXT();

case CON_ADDWEAPON:
    ld_con_instruction++;
    addweapon(p, instruction_number(0), 0);
    ld_con_instruction++;
    CON_NEXT();

case CON_WEAPON:
    /* The original ignores the operand while consuming its word. */
    (void)instruction_index(1, "CON weapon operand is outside the script buffer");
    ld_con_instruction += 2;
    CON_NEXT();

case CON_ADDHEALTH:
    ld_con_instruction++;
    value = instruction_number(0);
    if (!ud.debug && ps[p].shield_amount > 0)
        ps[p].shield_amount -= 4;
    else if (ps[p].health > 0)
        ps[p].health += value;
    else
        ps[p].health = 0;
    ld_con_instruction++;
    CON_NEXT();

case CON_STATE: {
    ld_con_ref resume = ld_con_instruction + 2;

    ld_con_instruction = jump_target("CON state operand is outside the script buffer",
                                    "CON state operand does not identify a script instruction");
    while (!parse(i, p, x))
        ;
    ld_con_instruction = resume;
    CON_NEXT();
}

case CON_LBRACE:
    ld_con_instruction++;
    while (!parse(i, p, x))
        ;
    CON_NEXT();

case CON_MOVE:
    LD_ACTOR_SCALAR(hittype[i][ACTOR_MOVE_COUNT]) = 0;
    ld_con_instruction++;
    /* Copy provenance, including scalar zero. Move flags are numeric. */
    LD_ACTOR_SCRIPT(hittype[i][ACTOR_MOVE_PTR],
                   instruction_index(0, "CON move operand is outside the script buffer"));
    ld_con_instruction++;
    sprite[i].hitag = next_instruction_number();
    if (sprite[i].hitag & FACE_EXIT)
        sprite[i].ang = furthestangle(i, 8);
    CON_NEXT();

case CON_SPAWN:
    ld_con_instruction++;
    spawn(i, instruction_number(0));
    ld_con_instruction++;
    CON_NEXT();

case CON_IFWASWEAPON:
    ld_con_instruction++;
    value = instruction_number(0);
    PARSE_IF(hit_sprite >= 0 && value == sprite[hit_sprite].picnum);
    CON_NEXT();

case CON_IFACTION:
    ld_con_instruction++;
    /* Equality uses historical bits, including scalar/reference collisions. */
    PARSE_IF(hittype[i][ACTOR_ACTION_PTR] == instruction_number(0));
    CON_NEXT();

case CON_IFACTIONCOUNT:
    ld_con_instruction++;
    PARSE_IF(instruction_number(0) <= hittype[i][ACTOR_ACTION_COUNT]);
    CON_NEXT();

case CON_RESETACTIONCOUNT:
    ld_con_instruction++;
    LD_ACTOR_SCALAR(hittype[i][ACTOR_ACTION_COUNT]) = 0;
    CON_NEXT();

case CON_DEBRIS:
    ld_con_instruction++;
    for (j = 0; j < instruction_number(0); j++)
        EGS(sprite[i].sectnum, sprite[i].x, sprite[i].y, sprite[i].z, 0,
            SCRAP1 + krand() % 11, -8, 32, 32, krand() & 2047,
            64 + (krand() & 128), -(krand() & 511) - 512, i, 5);
    ld_con_instruction++;
    CON_NEXT();

case CON_IFSKILL:
    ld_con_instruction++;
    PARSE_IF(ps[p].skill < instruction_number(0));
    CON_NEXT();

case CON_CSTAT:
    ld_con_instruction++;
    sprite[i].cstat = instruction_number(0);
    ld_con_instruction++;
    CON_NEXT();

case CON_IFMOVE:
    ld_con_instruction++;
    /* Like ifaction, equality consumes both operands as numbers. */
    PARSE_IF(hittype[i][ACTOR_MOVE_PTR] == instruction_number(0));
    CON_NEXT();

case CON_RESETPLAYER:
    ld_con_instruction++;
    resetplayer(p);
    CON_NEXT();

case CON_IFONWATER:
    /* A detached miss effect has no water environment. */
    PARSE_IF(sprite[i].sectnum >= 0 && sprite[i].sectnum < numsectors &&
        (sector[sprite[i].sectnum].lotag & 32767) == 1 &&
        sector[sprite[i].sectnum].floorz - sprite[i].z < (sprite[i].yrepeat << 7));
    CON_NEXT();

case CON_IFINWATER:
    PARSE_IF(sprite[i].sectnum >= 0 && sprite[i].sectnum < numsectors &&
        (sector[sprite[i].sectnum].lotag & 32767) == 2);
    CON_NEXT();

case CON_IFPLAYERSWEAPON:
    ld_con_instruction++;
    PARSE_IF(ps[p].current_weapon == instruction_number(0));
    CON_NEXT();

case CON_IFMOVECOUNT:
    ld_con_instruction++;
    PARSE_IF(hittype[i][ACTOR_MOVE_COUNT] >= instruction_number(0));
    CON_NEXT();

case CON_RESETMOVECOUNT:
    ld_con_instruction++;
    LD_ACTOR_SCALAR(hittype[i][ACTOR_MOVE_COUNT]) = 0;
    CON_NEXT();

case CON_ADDINVENTORY:
    ld_con_instruction++;
    switch (instruction_number(0)) {
    case 0: ps[p].inventory[2] = 1; break;
    case 1: ps[p].inventory[3] = 1; break;
    case 2: ps[p].inventory[0] = 1; break;
    case 3: ps[p].inventory[4] = 1; break;
    case 4: ps[p].inventory[1] = 1; break;
    }
    ld_con_instruction++;
    CON_NEXT();

case CON_ADDAMMO:
    ld_con_instruction++;
    ps[p].ammo_amount += next_instruction_number();
    CON_NEXT();

case CON_HITRADIUS:
    hitradius(i, instruction_number(1), instruction_number(2));
    ld_con_instruction += 3;
    CON_NEXT();

case CON_IFP: {
        /* Compiler-steered widths keep the IFSTRENGTH opcode and pointer in separate registers. */
        ld_con_instruction++;
        value = instruction_number(0);
        j = 0;
        speed = syncvel[p] + syncsvel[p];
        if ((value & 8) && ps[p].on_ground && (syncbits[p] & SB_CROUCH))
            j = 1;
        else if (((unsigned char)value & 16) && !ps[p].jumping_counter && !ps[p].on_ground &&
            sector[ps[p].cursectnum].floorz - ps[p].posz > 18432)
            j = 1;
        else if ((value & 32) && ps[p].jumping_counter > 348)
            j = 1;
        else if ((value & 1) && speed >= 0 && speed < 8)
            j = 1;
        else if ((value & 2) && speed >= 8 && !(syncbits[p] & SB_RUN))
            j = 1;
        else if ((value & 4) && speed >= 8 && (syncbits[p] & SB_RUN))
            j = 1;
        else if ((value & 64) && sprite[i].z - 12288 > ps[p].posz)
            j = 1;
        else if ((value & 128) && speed <= -8 && !(syncbits[p] & SB_RUN))
            j = 1;
        else if ((value & 256) && speed <= -8 && (syncbits[p] & SB_RUN))
            j = 1;
        else if ((value & 512) && ps[p].look_ang < -128)
            j = 1;
        else if ((value & 1024) && ps[p].look_ang > 128)
            j = 1;
        else if ((unsigned short)value & 2048) {
            /* Original sprite[-1].ang aliases extra[MAXEXTRAS-2].tag[0]. */
            if (((((sprite[i].ang + 3200 - ld_legacy_sprite_angle(ud.camerasprite)) & 2047) >> 8) & 7) < 2)
                j = 1;
        } else if ((value & 4096) && ps[p].fire_flag)
            j = 1;
        else if ((value & 8192) && ps[p].on_ground)
            j = 1;
        else if ((value & 16384) && ps[p].jetpack_on)
            j = 1;
        PARSE_IF(j);
        CON_NEXT();
}

case CON_ADDRAMMO:
    ld_con_instruction++;
    ps[p].ammo_r_amount += next_instruction_number();
    CON_NEXT();

case CON_SINK:
    sprite[i].z += 4096;
    sprite[i].xvel >>= 1;
    ld_con_instruction++;
    CON_NEXT();

case CON_IFSTRENGTH:
    ld_con_instruction++;
    if (sprite[i].picnum == APLAYER)
        j = ps[sprite[i].yvel].health;
    else
        j = sprite[i].extra;
    PARSE_IF(j <= instruction_number(0));
    CON_NEXT();

case CON_BLOOD:
    ld_con_instruction++;
    for (j = 0; j < instruction_number(0); j++)
        EGS(sprite[i].sectnum, sprite[i].x, sprite[i].y, sprite[i].z - 8192,
            krand() & 2, BLOOD, -16, 8 + (krand() & 7), 8 + (krand() & 7),
            sprite[i].ang + (krand() & 127), 0, -1024 - (krand() & 255), i, 5);
    ld_con_instruction++;
    CON_NEXT();

case CON_GUTS:
    ld_con_instruction++;
    guts(i);
    CON_NEXT();

case CON_IFSPAWNEDBY:
    ld_con_instruction++;
    value = instruction_number(0);
    PARSE_IF(sprite[i].owner >= 0 && sprite[i].owner == value);
    CON_NEXT();

case CON_ENDA:
case CON_BREAK:
case CON_ENDS:
    CON_STOP();

default:
    Bsprintf(tempbuf, "%d", sprite[i].picnum);
    gameexit(tempbuf);
    CON_STOP();
}
return 0;
#undef CON_STOP
#undef CON_NEXT
#undef PARSE_IF
}

/* Execute sprite i's actor script (starting after its four-word actor header) for one game tick. */
void execute(short i, short p, int32_t x)
{
    unsigned tile = (unsigned)sprite[i].picnum;
    if (tile >= LD_CON_ACTOR_TILES || ld_con_actor_roots[tile] == LD_CON_NULL)
        return;
    if (!ld_con_ref_fits(ld_con_actor_roots[tile], 5))
        ld_fatal("CON actor entry is outside the script buffer");
    ld_con_instruction = ld_con_actor_roots[tile];
    killit_flag = 0;
    hit_sprite = -1;
    cached_cansee = -1;
    ld_con_instruction += 4;
    /* Resolve the action by its cell tag. Frame fields are numeric words. */
    const int32_t *action = ld_actor_script_span(i, ACTOR_ACTION_PTR, LD_ACTOR_ACTION_WORDS);
    if (action) {
        sprite[i].lotag += synctics;
        if (sprite[i].lotag > action[4]) {
            int32_t step;
            LD_ACTOR_MODIFY(hittype[i][ACTOR_ACTION_COUNT])++;
            sprite[i].lotag = 0;
            step = action[3];
            LD_ACTOR_MODIFY(hittype[i][ACTOR_ACTION_FRAME]) += step;
        }
        if (klabs(hittype[i][ACTOR_ACTION_FRAME]) >=
            klabs(action[1] * action[3]))
            LD_ACTOR_SCALAR(hittype[i][ACTOR_ACTION_FRAME]) = 0;
    }

    while (!parse(i, p, x))
        ;
    if (killit_flag)
        goto delete_actor;
    move_actor(i, p, x);
    return;

delete_actor:
    deletesprite(i);
}

} // namespace lameduke
