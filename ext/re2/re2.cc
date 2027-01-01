/*
 * re2 (https://github.com/mudge/re2)
 * Ruby bindings to RE2, a "fast, safe, thread-friendly alternative to
 * backtracking regular expression engines like those used in PCRE, Perl, and
 * Python".
 *
 * Copyright (c) 2010, Paul Mucur (https://mudge.name)
 * Released under the BSD Licence, please see LICENSE.txt
 */

#include <cstdint>

#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <re2/re2.h>
#include <re2/set.h>
#include <ruby.h>
#include <ruby/encoding.h>
#include <ruby/thread.h>

#define BOOL2RUBY(v) (v ? Qtrue : Qfalse)

/* Before Ruby 4.1, GC compaction can make a string unreadable without the GVL. */
#ifndef HAVE_RB_STR_NO_GVL_SAFE_ACQUIRE
static VALUE rb_str_no_gvl_safe_acquire(VALUE orig) {
  return rb_str_new_frozen(orig);
}

static void rb_str_no_gvl_safe_release(VALUE, VALUE) {}
#endif

typedef struct {
  RE2 *pattern;
} re2_pattern;

typedef struct {
  long start;
  long length;
} re2_match_range;

typedef struct {
  re2_match_range *matches;
  int number_of_matches;
  VALUE regexp, text;
} re2_matchdata;

typedef struct {
  long offset;
  int number_of_capturing_groups;
  bool eof;
  VALUE regexp, text;
} re2_scanner;

typedef struct {
  RE2::Set *set;
  bool compiled;
} re2_set;

static const long GVL_RELEASE_MIN_LENGTH = 4096;

static bool re2_hold_gvl(VALUE text) {
  return RSTRING_LEN(text) < GVL_RELEASE_MIN_LENGTH;
}

struct nogvl_match_arg {
  const RE2 *pattern;
  re2::StringPiece text;
  size_t startpos;
  size_t endpos;
  RE2::Anchor anchor;
  re2::StringPiece *matches;
  int n;
  bool matched;
};

static void *nogvl_match(void *ptr) {
  auto *arg = static_cast<nogvl_match_arg *>(ptr);
#ifdef HAVE_ENDPOS_ARGUMENT
  arg->matched = arg->pattern->Match(
      arg->text, arg->startpos, arg->endpos,
      arg->anchor, arg->matches, arg->n);
#else
  arg->matched = arg->pattern->Match(
      arg->text, arg->startpos,
      arg->anchor, arg->matches, arg->n);
#endif
  return nullptr;
}

static bool re2_match_without_gvl(
    const RE2 *pattern, VALUE text, size_t startpos, size_t endpos,
    RE2::Anchor anchor, re2::StringPiece *matches, int n,
    const char **text_ptr = nullptr) {
  bool hold_gvl = re2_hold_gvl(text);
  VALUE safe_text = hold_gvl ? text : rb_str_no_gvl_safe_acquire(text);

  nogvl_match_arg arg;
  arg.pattern = pattern;
  arg.text = re2::StringPiece(RSTRING_PTR(safe_text), RSTRING_LEN(safe_text));
  if (text_ptr) {
    *text_ptr = arg.text.data();
  }
  arg.startpos = startpos;
  arg.endpos = endpos;
  arg.anchor = anchor;
  arg.matches = matches;
  arg.n = n;
  arg.matched = false;

  if (hold_gvl) {
    nogvl_match(&arg);
    return arg.matched;
  }

  /* Abseil's synchronization primitives (SRWLOCK, SleepConditionVariableSRW)
   * are incompatible with Ruby's Win32 Mutex-based GVL, causing
   * WAIT_ABANDONED crashes when multiple threads match concurrently.
   */
#ifdef _WIN32
  nogvl_match(&arg);
#else
  /* No unblocking function is needed: RE2 matching is CPU-bound computation,
   * not a blocking system call, so a signal cannot safely interrupt it.
   */
  rb_thread_call_without_gvl(nogvl_match, &arg, NULL, NULL);
#endif

  rb_str_no_gvl_safe_release(text, safe_text);
  RB_GC_GUARD(safe_text);

  return arg.matched;
}

struct nogvl_call {
  void *(*func)(void *);
  void *arg;
};

static VALUE nogvl_call_run(VALUE ptr) {
  auto *call = reinterpret_cast<nogvl_call *>(ptr);

#ifdef _WIN32
  call->func(call->arg);
#else
  rb_thread_call_without_gvl(call->func, call->arg, NULL, NULL);
#endif

  return Qnil;
}

static int re2_protect_without_gvl(void *(*func)(void *), void *arg,
    bool hold_gvl) {
  if (hold_gvl) {
    func(arg);
    return 0;
  }

  nogvl_call call = {func, arg};
  int state;

  rb_protect(nogvl_call_run, reinterpret_cast<VALUE>(&call), &state);

  return state;
}

struct nogvl_set_match_arg {
  const RE2::Set *set;
  re2::StringPiece text;
  std::vector<int> *v;
#ifdef HAVE_ERROR_INFO_ARGUMENT
  RE2::Set::ErrorInfo *error_info;
#endif
};

static void *nogvl_set_match(void *ptr) {
  auto *arg = static_cast<nogvl_set_match_arg *>(ptr);
#ifdef HAVE_ERROR_INFO_ARGUMENT
  if (arg->error_info) {
    arg->set->Match(arg->text, arg->v, arg->error_info);
  } else {
    arg->set->Match(arg->text, arg->v);
  }
#else
  arg->set->Match(arg->text, arg->v);
#endif
  return nullptr;
}

struct nogvl_replace_arg {
  std::string *str;
  const RE2 *pattern;
  re2::StringPiece string_pattern;
  re2::StringPiece rewrite;
};

static void *nogvl_replace(void *ptr) {
  auto *arg = static_cast<nogvl_replace_arg *>(ptr);
  if (arg->pattern) {
    RE2::Replace(arg->str, *arg->pattern, arg->rewrite);
  } else {
    RE2::Replace(arg->str, arg->string_pattern, arg->rewrite);
  }
  return nullptr;
}

static void *nogvl_global_replace(void *ptr) {
  auto *arg = static_cast<nogvl_replace_arg *>(ptr);
  if (arg->pattern) {
    RE2::GlobalReplace(arg->str, *arg->pattern, arg->rewrite);
  } else {
    RE2::GlobalReplace(arg->str, arg->string_pattern, arg->rewrite);
  }
  return nullptr;
}

struct nogvl_extract_arg {
  re2::StringPiece text;
  const RE2 *pattern;
  re2::StringPiece string_pattern;
  re2::StringPiece rewrite;
  std::string *out;
  bool extracted;
};

static void *nogvl_extract(void *ptr) {
  auto *arg = static_cast<nogvl_extract_arg *>(ptr);
  if (arg->pattern) {
    arg->extracted = RE2::Extract(arg->text, *arg->pattern,
        arg->rewrite, arg->out);
  } else {
    arg->extracted = RE2::Extract(arg->text, RE2(arg->string_pattern),
        arg->rewrite, arg->out);
  }
  return nullptr;
}

static std::string group_name(VALUE key) {
  VALUE str = SYMBOL_P(key) ? rb_sym2str(key) : key;
  str = rb_str_conv_enc(str, rb_enc_get(str), rb_utf8_encoding());

  return std::string(RSTRING_PTR(str), RSTRING_LEN(str));
}

VALUE re2_mRE2, re2_cRegexp, re2_cMatchData, re2_cScanner, re2_cSet,
      re2_eSetMatchError, re2_eSetUnsupportedError, re2_eRegexpUnsupportedError;

/* Symbols used in RE2 options. */
static ID id_utf8, id_posix_syntax, id_longest_match, id_log_errors,
          id_max_mem, id_literal, id_never_nl, id_case_sensitive,
          id_perl_classes, id_word_boundary, id_one_line, id_unanchored,
          id_anchor, id_anchor_start, id_anchor_both, id_exception,
          id_submatches, id_startpos, id_endpos, id_symbolize_names;

inline VALUE encoded_str_new(const char *str, long length, RE2::Options::Encoding encoding) {
  if (encoding == RE2::Options::EncodingUTF8) {
    return rb_utf8_str_new(str, length);
  }

  VALUE string = rb_str_new(str, length);
  rb_enc_associate_index(string, rb_enc_find_index("ISO-8859-1"));

  return string;
}

static void parse_re2_options(RE2::Options* re2_options, const VALUE options) {
  if (TYPE(options) != T_HASH) {
    rb_raise(rb_eArgError, "options should be a hash");
  }

  VALUE utf8 = rb_hash_aref(options, ID2SYM(id_utf8));
  if (!NIL_P(utf8)) {
    re2_options->set_encoding(RTEST(utf8) ? RE2::Options::EncodingUTF8 : RE2::Options::EncodingLatin1);
  }

  VALUE posix_syntax = rb_hash_aref(options, ID2SYM(id_posix_syntax));
  if (!NIL_P(posix_syntax)) {
    re2_options->set_posix_syntax(RTEST(posix_syntax));
  }

  VALUE longest_match = rb_hash_aref(options, ID2SYM(id_longest_match));
  if (!NIL_P(longest_match)) {
    re2_options->set_longest_match(RTEST(longest_match));
  }

  VALUE log_errors = rb_hash_aref(options, ID2SYM(id_log_errors));
  if (!NIL_P(log_errors)) {
    re2_options->set_log_errors(RTEST(log_errors));
  }

  VALUE max_mem = rb_hash_aref(options, ID2SYM(id_max_mem));
  if (!NIL_P(max_mem)) {
    re2_options->set_max_mem(NUM2INT(max_mem));
  }

  VALUE literal = rb_hash_aref(options, ID2SYM(id_literal));
  if (!NIL_P(literal)) {
    re2_options->set_literal(RTEST(literal));
  }

  VALUE never_nl = rb_hash_aref(options, ID2SYM(id_never_nl));
  if (!NIL_P(never_nl)) {
    re2_options->set_never_nl(RTEST(never_nl));
  }

  VALUE case_sensitive = rb_hash_aref(options, ID2SYM(id_case_sensitive));
  if (!NIL_P(case_sensitive)) {
    re2_options->set_case_sensitive(RTEST(case_sensitive));
  }

  VALUE perl_classes = rb_hash_aref(options, ID2SYM(id_perl_classes));
  if (!NIL_P(perl_classes)) {
    re2_options->set_perl_classes(RTEST(perl_classes));
  }

  VALUE word_boundary = rb_hash_aref(options, ID2SYM(id_word_boundary));
  if (!NIL_P(word_boundary)) {
    re2_options->set_word_boundary(RTEST(word_boundary));
  }

  VALUE one_line = rb_hash_aref(options, ID2SYM(id_one_line));
  if (!NIL_P(one_line)) {
    re2_options->set_one_line(RTEST(one_line));
  }
}

static void re2_matchdata_mark(void *ptr) {
  re2_matchdata *m = static_cast<re2_matchdata *>(ptr);
  rb_gc_mark_movable(m->regexp);

  /* Text must not be movable because we read from its underlying buffer
   * while allocating strings; moving the string would invalidate the pointer.
   */
  rb_gc_mark(m->text);
}

static void re2_matchdata_compact(void *ptr) {
  re2_matchdata *m = static_cast<re2_matchdata *>(ptr);
  m->regexp = rb_gc_location(m->regexp);
}

static void re2_matchdata_free(void *ptr) {
  re2_matchdata *m = static_cast<re2_matchdata *>(ptr);
  xfree(m->matches);
  xfree(m);
}

static size_t re2_matchdata_memsize(const void *ptr) {
  const re2_matchdata *m = static_cast<const re2_matchdata *>(ptr);
  size_t size = sizeof(*m);
  if (m->matches) {
    size += sizeof(*m->matches) * m->number_of_matches;
  }

  return size;
}

static const rb_data_type_t re2_matchdata_data_type = {
  "RE2::MatchData",
  {
    re2_matchdata_mark,
    re2_matchdata_free,
    re2_matchdata_memsize,
    re2_matchdata_compact
  },
  0,
  0,
  // IMPORTANT: WB_PROTECTED objects must only use the RB_OBJ_WRITE()
  // macro to update VALUE references, as to trigger write barriers.
  RUBY_TYPED_FREE_IMMEDIATELY | RUBY_TYPED_WB_PROTECTED
};

static void re2_scanner_mark(void *ptr) {
  re2_scanner *s = static_cast<re2_scanner *>(ptr);
  rb_gc_mark_movable(s->regexp);

  /* Text must not be movable because we read from its underlying buffer
   * while allocating strings; moving the string would invalidate the pointer.
   */
  rb_gc_mark(s->text);
}

static void re2_scanner_compact(void *ptr) {
  re2_scanner *s = static_cast<re2_scanner *>(ptr);
  s->regexp = rb_gc_location(s->regexp);
}

static size_t re2_scanner_memsize(const void *ptr) {
  const re2_scanner *s = static_cast<const re2_scanner *>(ptr);

  return sizeof(*s);
}

static const rb_data_type_t re2_scanner_data_type = {
  "RE2::Scanner",
  {
    re2_scanner_mark,
    RUBY_DEFAULT_FREE,
    re2_scanner_memsize,
    re2_scanner_compact
  },
  0,
  0,
  // IMPORTANT: WB_PROTECTED objects must only use the RB_OBJ_WRITE()
  // macro to update VALUE references, as to trigger write barriers.
  RUBY_TYPED_FREE_IMMEDIATELY | RUBY_TYPED_WB_PROTECTED
};

/* RE2 cannot report its memory use so estimate it from the program size. */
static ssize_t re2_pattern_memsize(const RE2 *pattern) {
  return 1024 + 256 * (pattern->ok() ? pattern->ProgramSize() : 0);
}

static void re2_regexp_free(void *ptr) {
  re2_pattern *p = static_cast<re2_pattern *>(ptr);
  if (p->pattern) {
    rb_gc_adjust_memory_usage(-re2_pattern_memsize(p->pattern));
    delete p->pattern;
  }
  xfree(p);
}

static size_t re2_regexp_memsize(const void *ptr) {
  const re2_pattern *p = static_cast<const re2_pattern *>(ptr);
  size_t size = sizeof(*p);
  if (p->pattern) {
    size += re2_pattern_memsize(p->pattern);
  }

  return size;
}

static const rb_data_type_t re2_regexp_data_type = {
  "RE2::Regexp",
  {
    0,
    re2_regexp_free,
    re2_regexp_memsize,
  },
  0,
  0,
  // IMPORTANT: WB_PROTECTED objects must only use the RB_OBJ_WRITE()
  // macro to update VALUE references, as to trigger write barriers.
  RUBY_TYPED_FREE_IMMEDIATELY | RUBY_TYPED_WB_PROTECTED | RUBY_TYPED_FROZEN_SHAREABLE
};

static re2_pattern *unwrap_re2_regexp(VALUE self) {
  re2_pattern *p;
  TypedData_Get_Struct(self, re2_pattern, &re2_regexp_data_type, p);
  if (!p->pattern) {
    rb_raise(rb_eTypeError, "uninitialized RE2::Regexp");
  }
  return p;
}

static re2_matchdata *unwrap_re2_matchdata(VALUE self) {
  re2_matchdata *m;
  TypedData_Get_Struct(self, re2_matchdata, &re2_matchdata_data_type, m);
  if (!RTEST(m->regexp)) {
    rb_raise(rb_eTypeError, "uninitialized RE2::MatchData");
  }
  return m;
}

static re2_scanner *unwrap_re2_scanner(VALUE self) {
  re2_scanner *c;
  TypedData_Get_Struct(self, re2_scanner, &re2_scanner_data_type, c);
  if (!RTEST(c->regexp)) {
    rb_raise(rb_eTypeError, "uninitialized RE2::Scanner");
  }
  return c;
}

/*
 * Returns an array of names of all named capturing groups. Names are returned
 * in alphabetical order rather than definition order, as RE2 stores named
 * groups internally in a sorted map.
 *
 * Note RE2 stores capturing group names as UTF-8, even if the {RE2::Regexp}
 * sets the `:utf8` option to false so strings will always be returned in
 * UTF-8.
 *
 * @return [Array<String>] an array of names of named capturing groups
 * @example
 *   RE2::Regexp.new('(?P<a>\d+) (?P<b>\w+)').names #=> ["a", "b"]
 */
static VALUE re2_regexp_names(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  const auto& groups = p->pattern->NamedCapturingGroups();
  VALUE names = rb_ary_new2(groups.size());

  for (const auto& group : groups) {
    rb_ary_push(names, rb_utf8_str_new(group.first.data(), group.first.size()));
  }

  return names;
}

static VALUE re2_matchdata_allocate(VALUE klass) {
  re2_matchdata *m;

  return TypedData_Make_Struct(klass, re2_matchdata, &re2_matchdata_data_type,
      m);
}

static VALUE re2_matchdata_new(VALUE regexp, VALUE text,
    const re2::StringPiece *matches, int n, const char *text_ptr) {
  re2_matchdata *m;
  VALUE matchdata = TypedData_Make_Struct(re2_cMatchData, re2_matchdata,
      &re2_matchdata_data_type, m);

  m->matches = ALLOC_N(re2_match_range, n);
  m->number_of_matches = n;
  RB_OBJ_WRITE(matchdata, &m->regexp, regexp);
  RB_OBJ_WRITE(matchdata, &m->text, text);

  for (int i = 0; i < n; ++i) {
    if (matches[i].data() == nullptr) {
      m->matches[i].start = -1;
      m->matches[i].length = 0;
    } else {
      m->matches[i].start = matches[i].data() - text_ptr;
      m->matches[i].length = matches[i].size();
    }
  }

  return matchdata;
}

static VALUE re2_scanner_allocate(VALUE klass) {
  re2_scanner *c;

  return TypedData_Make_Struct(klass, re2_scanner, &re2_scanner_data_type, c);
}

/*
 * Returns a frozen copy of the text supplied when matching.
 *
 * If the text was already a frozen string, returns the original.
 *
 * @return [String] a frozen string with the text supplied when matching
 * @example
 *   m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *   m.string #=> "bob 123"
 */
static VALUE re2_matchdata_string(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);

  return m->text;
}

/*
 * Returns a frozen copy of the text supplied when incrementally matching with
 * {RE2::Regexp#scan}.
 *
 * If the text was already a frozen string, returns the original.
 *
 * @return [String] a frozen string with the text passed to {RE2::Regexp#scan}
 * @example
 *   c = RE2::Regexp.new('(\d+)').scan("foo")
 *   c.string #=> "foo"
 */
static VALUE re2_scanner_string(const VALUE self) {
  re2_scanner *c = unwrap_re2_scanner(self);

  return c->text;
}

/*
 * Returns whether the {RE2::Scanner} has consumed all input or not.
 *
 * @return [Boolean] whether the {RE2::Scanner} has consumed all input or not
 * @example
 *   c = RE2::Regexp.new('(\d+)').scan("foo")
 *   c.eof? #=> true
 */
static VALUE re2_scanner_eof(const VALUE self) {
  re2_scanner *c = unwrap_re2_scanner(self);

  return BOOL2RUBY(c->eof);
}

/*
 * Rewind the {RE2::Scanner} to the start of the string.
 *
 * @example
 *   s = RE2::Regexp.new('(\d+)').scan("1 2 3")
 *   e = s.to_enum
 *   e.scan #=> ["1"]
 *   e.scan #=> ["2"]
 *   s.rewind
 *   e.scan #=> ["1"]
 */
static VALUE re2_scanner_rewind(VALUE self) {
  re2_scanner *c = unwrap_re2_scanner(self);

  c->offset = 0;
  c->eof = false;

  return self;
}

static VALUE re2_scanner_initialize_copy(VALUE self, VALUE other) {
  if (self == other) return self;

  re2_scanner *self_c;
  re2_scanner *other_c = unwrap_re2_scanner(other);

  TypedData_Get_Struct(self, re2_scanner, &re2_scanner_data_type, self_c);

  RB_OBJ_WRITE(self, &self_c->regexp, other_c->regexp);
  RB_OBJ_WRITE(self, &self_c->text, other_c->text);
  self_c->number_of_capturing_groups = other_c->number_of_capturing_groups;
  self_c->eof = other_c->eof;
  self_c->offset = other_c->offset;

  return self;
}

static VALUE re2_scanner_next(VALUE self, bool matchdata);

/*
 * Scan the given text incrementally for matches using
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L562-L588
 * `Match`}, returning an array of submatches on each subsequent
 * call. Returns `nil` if no matches are found or an empty array for every
 * match if the pattern has no capturing groups.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @return [Array<String>] if the pattern has capturing groups
 * @return [[]] if the pattern does not have capturing groups
 * @return [nil] if no matches are found
 * @example
 *   s = RE2::Regexp.new('(\w+)').scan("Foo bar baz")
 *   s.scan #=> ["Foo"]
 *   s.scan #=> ["bar"]
 */
static VALUE re2_scanner_scan(VALUE self) {
  return re2_scanner_next(self, false);
}

/*
 * Scan the given text incrementally as {#scan} does but return the next
 * match as an {RE2::MatchData} with the overall match, any named groups and
 * their offsets within the whole text. Returns `nil` if no matches are found.
 *
 * The scanner only searches the text after the previous match, as RE2's
 * `FindAndConsume` does, so `^` and `\b` can match immediately after the
 * previous match. An empty match uses up no text. When the scanner finds an
 * empty match ahead of where its search started, the next search therefore
 * starts at that match and can find it again before the scanner moves past
 * it. An empty match at the end of the text is only found once, e.g. `(?m)$`
 * matches `"a\nb"` at offsets 1, 1 and 3.
 *
 * @return [RE2::MatchData] the next match
 * @return [nil] if no matches are found
 * @example
 *   s = RE2::Regexp.new('\w+').scan("Foo bar baz")
 *   s.match #=> #<RE2::MatchData "Foo">
 *   s.match #=> #<RE2::MatchData "bar">
 */
static VALUE re2_scanner_match(VALUE self) {
  return re2_scanner_next(self, true);
}

/*
 * Calls the given block with an {RE2::MatchData} for every remaining match,
 * as returned by {#match}, or returns an `Enumerator` of them if no block is
 * given.
 *
 * @yieldparam [RE2::MatchData] match each remaining match in turn
 * @return [RE2::Scanner, Enumerator] the scanner if a block is given,
 *   otherwise an `Enumerator`
 * @example
 *   s = RE2::Regexp.new('\d+').scan("1 22 333")
 *   s.each_match.map(&:to_s) #=> ["1", "22", "333"]
 */
static VALUE re2_scanner_each_match(VALUE self) {
  RETURN_ENUMERATOR(self, 0, 0);

  VALUE matchdata;

  while (!NIL_P(matchdata = re2_scanner_next(self, true))) {
    rb_yield(matchdata);
  }

  return self;
}

static VALUE re2_scanner_next(VALUE self, bool matchdata) {
  re2_scanner *c = unwrap_re2_scanner(self);
  re2_pattern *p = unwrap_re2_regexp(c->regexp);

  if (c->eof) {
    return Qnil;
  }

  re2::StringPiece input(RSTRING_PTR(c->text) + c->offset,
      RSTRING_LEN(c->text) - c->offset);
  re2::StringPiece::size_type original_input_size = input.size();

  VALUE matches_buffer;
  re2::StringPiece *matches = ALLOCV_N(re2::StringPiece, matches_buffer,
      c->number_of_capturing_groups + 1);

  nogvl_match_arg arg;
  arg.pattern = p->pattern;
  arg.text = input;
  arg.startpos = 0;
  arg.endpos = input.size();
  arg.anchor = RE2::UNANCHORED;
  arg.matches = matches;
  arg.n = c->number_of_capturing_groups + 1;
  arg.matched = false;
  nogvl_match(&arg);

  VALUE result = Qnil;

  if (arg.matched) {
    input.remove_prefix(matches[0].data() - input.data() + matches[0].size());

    re2::StringPiece::size_type new_input_size = input.size();
    bool input_advanced = new_input_size < original_input_size;

    if (matchdata) {
      result = re2_matchdata_new(c->regexp, c->text, matches, arg.n,
          RSTRING_PTR(c->text));
    } else {
      result = rb_ary_new2(c->number_of_capturing_groups);

      for (int i = 1; i <= c->number_of_capturing_groups; ++i) {
        if (matches[i].data() == nullptr) {
          rb_ary_push(result, Qnil);
        } else {
          rb_ary_push(result, encoded_str_new(matches[i].data(),
                matches[i].size(),
                p->pattern->options().encoding()));
        }
      }
    }

    /* Check whether we've exhausted the input yet. */
    c->eof = new_input_size == 0;

    /* If the match didn't advance the input, we need to do this ourselves,
     * advancing by a whole character to avoid splitting multi-byte characters.
     *
     * The lookup table approach is taken from RE2's own Python extension: the
     * high 4 bits of a UTF-8 lead byte determine the character's byte length.
     *
     * See https://github.com/google/re2/blob/972a15cedd008d846f1a39b2e88ce48d7f166cbd/python/_re2.cc#L46-L48
     */
    if (!input_advanced && new_input_size > 0) {
      size_t char_size = 1;

      if (p->pattern->options().encoding() == RE2::Options::EncodingUTF8) {
        char_size = "\1\1\1\1\1\1\1\1\1\1\1\1\2\2\3\4"
            [(input[0] & 0xFF) >> 4];

        if (char_size > new_input_size) {
          char_size = new_input_size;
        }
      }

      input.remove_prefix(char_size);
    }

    c->offset = RSTRING_LEN(c->text) - input.size();
  }

  ALLOCV_END(matches_buffer);

  return result;
}

static re2_match_range *re2_matchdata_find_match(VALUE idx, const VALUE self) {
  if (!RB_INTEGER_TYPE_P(idx) && !SYMBOL_P(idx)) {
    StringValue(idx);
  }

  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  int id;

  if (RB_INTEGER_TYPE_P(idx)) {
    id = NUM2INT(idx);
  } else {
    const auto& groups = p->pattern->NamedCapturingGroups();
    auto search = groups.find(group_name(idx));

    if (search != groups.end()) {
      id = search->second;
    } else {
      return nullptr;
    }
  }

  if (id >= 0 && id < m->number_of_matches) {
    re2_match_range *match = &m->matches[id];

    if (match->start >= 0) {
      return match;
    }
  }

  return nullptr;
}

/*
 * Returns the number of elements in the {RE2::MatchData} (including the
 * overall match, submatches and any `nils`).
 *
 * @return [Integer] the number of elements
 * @example
 *   m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *   m.size   #=> 2
 *   m.length #=> 2
 */
static VALUE re2_matchdata_size(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);

  return INT2FIX(m->number_of_matches);
}

/*
 * Returns the offset of the start of the nth element of the {RE2::MatchData}.
 *
 * @param [Integer, String, Symbol] n the name or number of the submatch
 * @return [Integer, nil] the offset of the start of the match or `nil` if
 *   there is no such submatch
 * @example
 *   m = RE2::Regexp.new('ob (\d+)').partial_match("bob 123")
 *   m.begin(0) #=> 1
 *   m.begin(1) #=> 4
 */
static VALUE re2_matchdata_begin(const VALUE self, VALUE n) {
  re2_matchdata *m = unwrap_re2_matchdata(self);

  re2_match_range *match = re2_matchdata_find_match(n, self);
  if (match == nullptr) {
    return Qnil;
  }

  long offset = match->start;

  return LONG2NUM(rb_str_sublen(m->text, offset));
}

/*
 * Returns the offset of the character following the end of the nth element of
 * the {RE2::MatchData}.
 *
 * @param [Integer, String, Symbol] n the name or number of the match
 * @return [Integer, nil] the offset of the character following the end of the
 *   match or `nil` if there is no such match
 * @example
 *   m = RE2::Regexp.new('ob (\d+) b').partial_match("bob 123 bob")
 *   m.end(0) #=> 9
 *   m.end(1) #=> 7
 */
static VALUE re2_matchdata_end(const VALUE self, VALUE n) {
  re2_matchdata *m = unwrap_re2_matchdata(self);

  re2_match_range *match = re2_matchdata_find_match(n, self);
  if (match == nullptr) {
    return Qnil;
  }

  long offset = match->start + match->length;

  return LONG2NUM(rb_str_sublen(m->text, offset));
}

/*
 * Returns the portion of the original string before the match.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @return [String] the portion of the original string before the match
 * @example
 *   m = RE2::Regexp.new('(\d+)').partial_match("bob 123 456")
 *   m.pre_match #=> "bob "
 */
static VALUE re2_matchdata_pre_match(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  re2_match_range *match = &m->matches[0];
  if (match->start < 0) {
    return Qnil;
  }

  long offset = match->start;

  return encoded_str_new(RSTRING_PTR(m->text), offset,
      p->pattern->options().encoding());
}

/*
 * Returns the portion of the original string after the match.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @return [String] the portion of the original string after the match
 * @example
 *   m = RE2::Regexp.new('(\d+)').partial_match("bob 123 456")
 *   m.post_match #=> " 456"
 */
static VALUE re2_matchdata_post_match(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  re2_match_range *match = &m->matches[0];
  if (match->start < 0) {
    return Qnil;
  }

  long start = match->start + match->length;
  long remaining = RSTRING_LEN(m->text) - start;

  VALUE string = rb_str_subseq(m->text, start, remaining);
  rb_enc_associate_index(string,
      p->pattern->options().encoding() == RE2::Options::EncodingUTF8
          ? rb_utf8_encindex()
          : rb_enc_find_index("ISO-8859-1"));
  ENC_CODERANGE_CLEAR(string);

  return string;
}

/*
 * Returns a two-element array containing the beginning and ending offsets of
 * the nth match.
 *
 * @param [Integer, String, Symbol] n the name or number of the match
 * @return [Array<Integer>, nil] a two-element array with the beginning and
 *   ending offsets of the match or `nil` if there is no such match
 * @example
 *   m = RE2::Regexp.new('ob (\d+)').partial_match("bob 123")
 *   m.offset(0) #=> [1, 7]
 *   m.offset(1) #=> [4, 7]
 */
static VALUE re2_matchdata_offset(const VALUE self, VALUE n) {
  re2_matchdata *m = unwrap_re2_matchdata(self);

  re2_match_range *match = re2_matchdata_find_match(n, self);
  if (match == nullptr) {
    return Qnil;
  }

  long start = match->start;
  long end_pos = start + match->length;

  VALUE array = rb_ary_new2(2);
  rb_ary_push(array, LONG2NUM(rb_str_sublen(m->text, start)));
  rb_ary_push(array, LONG2NUM(rb_str_sublen(m->text, end_pos)));

  return array;
}

/*
 * Returns the byte offset of the start of the nth element of the
 * {RE2::MatchData}, like Ruby's `MatchData#bytebegin`. This is cheaper than
 * {RE2::MatchData#begin} as it does not need to count characters.
 *
 * @param [Integer, String, Symbol] n the name or number of the submatch
 * @return [Integer, nil] the byte offset of the start of the match or `nil` if
 *   there is no such submatch
 * @example
 *   m = RE2::Regexp.new('(Ruby)').partial_match("I ♥ Ruby")
 *   m.bytebegin(0) #=> 6
 *   m.begin(0)     #=> 4
 */
static VALUE re2_matchdata_bytebegin(const VALUE self, VALUE n) {
  re2_match_range *match = re2_matchdata_find_match(n, self);
  if (match == nullptr) {
    return Qnil;
  }

  return LONG2NUM(match->start);
}

/*
 * Returns the byte offset of the byte following the end of the nth element of
 * the {RE2::MatchData}, like Ruby's `MatchData#byteend`. This is cheaper than
 * {RE2::MatchData#end} as it does not need to count characters.
 *
 * @param [Integer, String, Symbol] n the name or number of the match
 * @return [Integer, nil] the byte offset of the byte following the end of the
 *   match or `nil` if there is no such match
 * @example
 *   m = RE2::Regexp.new('(Ruby)').partial_match("I ♥ Ruby")
 *   m.byteend(0) #=> 10
 *   m.end(0)     #=> 8
 */
static VALUE re2_matchdata_byteend(const VALUE self, VALUE n) {
  re2_match_range *match = re2_matchdata_find_match(n, self);
  if (match == nullptr) {
    return Qnil;
  }

  return LONG2NUM(match->start + match->length);
}

/*
 * Returns a two-element array containing the beginning and ending byte
 * offsets of the nth match, like Ruby's `MatchData#byteoffset`. This is
 * cheaper than {RE2::MatchData#offset} as it does not need to count
 * characters.
 *
 * @param [Integer, String, Symbol] n the name or number of the match
 * @return [Array<Integer>, nil] a two-element array with the beginning and
 *   ending byte offsets of the match or `nil` if there is no such match
 * @example
 *   m = RE2::Regexp.new('(Ruby)').partial_match("I ♥ Ruby")
 *   m.byteoffset(0) #=> [6, 10]
 *   m.offset(0)     #=> [4, 8]
 */
static VALUE re2_matchdata_byteoffset(const VALUE self, VALUE n) {
  re2_match_range *match = re2_matchdata_find_match(n, self);
  if (match == nullptr) {
    return Qnil;
  }

  VALUE array = rb_ary_new2(2);
  rb_ary_push(array, LONG2NUM(match->start));
  rb_ary_push(array, LONG2NUM(match->start + match->length));

  return array;
}

/*
 * Returns the length of the nth match in characters. This is equivalent to
 * `m[n].length` but without allocating a new string.
 *
 * @param [Integer, String, Symbol] n the name or number of the match
 * @return [Integer, nil] the length of the match or `nil` if there is no such
 *   match
 * @example
 *   m = RE2::Regexp.new('(?P<word>\w+) (?P<number>\d+)').partial_match("alice 123")
 *   m.match_length(0)       #=> 9
 *   m.match_length(1)       #=> 5
 *   m.match_length(:number) #=> 3
 */
static VALUE re2_matchdata_match_length(const VALUE self, VALUE n) {
  re2_matchdata *m = unwrap_re2_matchdata(self);

  re2_match_range *match = re2_matchdata_find_match(n, self);
  if (match == nullptr) {
    return Qnil;
  }

  const char *start = RSTRING_PTR(m->text) + match->start;
  long char_len = rb_enc_strlen(start, start + match->length, rb_enc_get(m->text));

  return LONG2NUM(char_len);
}

/*
 * Returns the {RE2::Regexp} used in the match.
 *
 * @return [RE2::Regexp] the regular expression used in the match
 * @example
 *   m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *   m.regexp #=> #<RE2::Regexp /(\d+)/>
 */
static VALUE re2_matchdata_regexp(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);

  return m->regexp;
}

/*
 * Returns the {RE2::Regexp} used in the {RE2::Scanner}.
 *
 * @return [RE2::Regexp] the regular expression used in the {RE2::Scanner}
 * @example
 *   c = RE2::Regexp.new('(\d+)').scan("bob 123")
 *   c.regexp #=> #<RE2::Regexp /(\d+)/>
 */
static VALUE re2_scanner_regexp(const VALUE self) {
  re2_scanner *c = unwrap_re2_scanner(self);

  return c->regexp;
}

static VALUE re2_regexp_allocate(VALUE klass) {
  re2_pattern *p;

  return TypedData_Make_Struct(klass, re2_pattern, &re2_regexp_data_type, p);
}

/*
 * Returns the array of matches including the overall match, submatches and any
 * `nil`s.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @return [Array<String, nil>] the array of matches
 * @example
 *   m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *   m.to_a #=> ["123", "123"]
 */
static VALUE re2_matchdata_to_a(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  VALUE array = rb_ary_new2(m->number_of_matches);
  for (int i = 0; i < m->number_of_matches; ++i) {
    re2_match_range *match = &m->matches[i];

    if (match->start < 0) {
      rb_ary_push(array, Qnil);
    } else {
      rb_ary_push(array, encoded_str_new(
            RSTRING_PTR(m->text) + match->start, match->length,
            p->pattern->options().encoding()));
    }
  }

  return array;
}

static VALUE re2_matchdata_nth_match(int nth, const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  if (nth < 0 || nth >= m->number_of_matches) {
    return Qnil;
  } else {
    re2_match_range *match = &m->matches[nth];

    if (match->start < 0) {
      return Qnil;
    } else {
      return encoded_str_new(
          RSTRING_PTR(m->text) + match->start, match->length,
          p->pattern->options().encoding());
    }
  }
}

static VALUE re2_matchdata_named_match(const std::string &name, const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  const auto& groups = p->pattern->NamedCapturingGroups();
  auto search = groups.find(name);

  if (search != groups.end()) {
    return re2_matchdata_nth_match(search->second, self);
  } else {
    return Qnil;
  }
}

/*
 * Retrieve zero, one or more matches by index or name.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @overload [](index)
 *   Access a particular match by index.
 *
 *   @param [Integer] index the index of the match to fetch
 *   @return [String, nil] the specified match or `nil` if it isn't present
 *   @example
 *     m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *     m[0] #=> "123"
 *
 * @overload [](start, length)
 *   Access a range of matches by starting index and length.
 *
 *   @param [Integer] start the index from which to start
 *   @param [Integer] length the number of elements to fetch
 *   @return [Array<String, nil>] the specified matches
 *   @example
 *     m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *     m[0, 1] #=> ["123"]
 *
 * @overload [](range)
 *   Access a range of matches by index.
 *
 *   @param [Range] range the range of match indexes to fetch
 *   @return [Array<String, nil>] the specified matches
 *   @example
 *     m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *     m[0..1] #=> ["123", "123"]
 *
 * @overload [](name)
 *   Access a particular match by name.
 *
 *   @param [String, Symbol] name the name of the match to fetch
 *   @return [String, nil] the specific match or `nil` if it isn't present
 *   @example
 *     m = RE2::Regexp.new('(?P<number>\d+)').partial_match("bob 123")
 *     m["number"] #=> "123"
 *     m[:number]  #=> "123"
 */
static VALUE re2_matchdata_aref(int argc, VALUE *argv, const VALUE self) {
  VALUE idx, rest;
  rb_scan_args(argc, argv, "11", &idx, &rest);
  unwrap_re2_matchdata(self);

  if (TYPE(idx) == T_STRING || SYMBOL_P(idx)) {
    return re2_matchdata_named_match(group_name(idx), self);
  } else if (!NIL_P(rest) || !RB_INTEGER_TYPE_P(idx) || NUM2INT(idx) < 0) {
    return rb_ary_aref(argc, argv, re2_matchdata_to_a(self));
  } else {
    return re2_matchdata_nth_match(NUM2INT(idx), self);
  }
}

/*
 * Returns the entire matched string.
 *
 * @return [String] the entire matched string
 * @example
 *   m = RE2::Regexp.new('(?P<number>\d+)').partial_match("bob 123")
 *   m.to_s #=> "123"
 */
static VALUE re2_matchdata_to_s(const VALUE self) {
  return re2_matchdata_nth_match(0, self);
}

/*
 * Returns a printable version of the match.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @return [String] a printable version of the match
 * @example
 *   m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *   m.inspect #=> "#<RE2::MatchData \"123\" 1:\"123\">"
 */
static VALUE re2_matchdata_inspect(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  std::ostringstream output;
  output << "#<RE2::MatchData";

  for (int i = 0; i < m->number_of_matches; ++i) {
    output << " ";

    if (i > 0) {
      output << i << ":";
    }

    VALUE match = re2_matchdata_nth_match(i, self);

    if (match == Qnil) {
      output << "nil";
    } else {
      output << "\"";
      output.write(RSTRING_PTR(match), RSTRING_LEN(match));
      output << "\"";
    }
  }

  output << ">";

  return encoded_str_new(output.str().data(), output.str().length(),
      p->pattern->options().encoding());
}

/*
 * Returns the array of submatches.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is
 * undefined).
 *
 * @return [Array<String, nil>] the array of submatches
 * @example
 *   m = RE2::Regexp.new('(\d+)').partial_match("bob 123")
 *   m.captures    #=> ["123"]
 *   m.deconstruct #=> ["123"]
 *
 * @example pattern matching
 *   case RE2::Regexp.new('(\d+) (\d+)').partial_match("bob 123 456")
 *   in x, y
 *     puts "Matched #{x} #{y}"
 *   else
 *     puts "Unrecognised match"
 *   end
 */
static VALUE re2_matchdata_deconstruct(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  VALUE array = rb_ary_new2(m->number_of_matches - 1);
  for (int i = 1; i < m->number_of_matches; ++i) {
    re2_match_range *match = &m->matches[i];

    if (match->start < 0) {
      rb_ary_push(array, Qnil);
    } else {
      rb_ary_push(array, encoded_str_new(
            RSTRING_PTR(m->text) + match->start, match->length,
            p->pattern->options().encoding()));
    }
  }

  return array;
}

/*
 * Returns a hash of capturing group names to submatches for pattern matching.
 *
 * As this is used by Ruby's pattern matching, it will return an empty hash if given
 * more keys than there are capturing groups. Given keys will populate the hash in
 * order but an invalid name will cause the hash to be immediately returned.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 * Capturing group names will always be returned in UTF-8.
 *
 * @return [Hash] a hash of capturing group names to submatches
 * @param [Array<Symbol>, nil] keys an array of `Symbol` capturing group names
 *   or `nil` to return all names
 * @example
 *   m = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').partial_match('123 abc')
 *   m.deconstruct_keys(nil)                #=> {numbers: "123", letters: "abc"}
 *   m.deconstruct_keys([:numbers])         #=> {numbers: "123"}
 *   m.deconstruct_keys([:fruit])           #=> {}
 *   m.deconstruct_keys([:letters, :fruit]) #=> {letters: "abc"}
 *
 * @example pattern matching
 *   case RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').partial_match('123 abc')
 *   in numbers:, letters:
 *     puts "Numbers: #{numbers}, letters: #{letters}"
 *   else
 *     puts "Unrecognised match"
 *   end
 */
static VALUE re2_matchdata_deconstruct_keys(const VALUE self, const VALUE keys) {
  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  const auto& groups = p->pattern->NamedCapturingGroups();
  VALUE capturing_groups = rb_hash_new();

  if (NIL_P(keys)) {
    for (const auto& group : groups) {
      rb_hash_aset(capturing_groups,
          rb_str_intern(rb_utf8_str_new(group.first.data(), group.first.size())),
          re2_matchdata_nth_match(group.second, self));
    }
  } else {
    Check_Type(keys, T_ARRAY);

    if (p->pattern->NumberOfCapturingGroups() >= RARRAY_LEN(keys)) {
      for (int i = 0; i < RARRAY_LEN(keys); ++i) {
        VALUE key = rb_ary_entry(keys, i);
        Check_Type(key, T_SYMBOL);
        auto search = groups.find(group_name(key));

        if (search != groups.end()) {
          rb_hash_aset(capturing_groups, key, re2_matchdata_nth_match(search->second, self));
        } else {
          break;
        }
      }
    }
  }

  return capturing_groups;
}

/*
 * Returns a hash of capturing group names to matched strings.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 * Capturing group names will always be returned in UTF-8.
 *
 * @overload named_captures
 *   Returns a hash with string keys.
 *
 *   @return [Hash] a hash of capturing group names to matching strings
 *   @example
 *     m = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').partial_match('123 abc')
 *     m.named_captures #=> {"numbers" => "123", "letters" => "abc"}
 *
 * @overload named_captures(symbolize_names:)
 *   Returns a hash with string or symbol keys.
 *
 *   @param [Boolean] symbolize_names whether to return group names as symbols
 *   @return [Hash] a hash of capturing group names to matching strings
 *   @example
 *     m = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').partial_match('123 abc')
 *     m.named_captures
 *     #=> {"numbers" => "123", "letters" => "abc"}
 *     m.named_captures(symbolize_names: true) #=> {numbers: "123", letters: "abc"}
 */
static VALUE re2_matchdata_named_captures(int argc, VALUE *argv, const VALUE self) {
  VALUE opts;
  rb_scan_args(argc, argv, "0:", &opts);

  bool symbolize = false;
  if (!NIL_P(opts)) {
    VALUE sym = rb_hash_aref(opts, ID2SYM(id_symbolize_names));
    symbolize = RTEST(sym);
  }

  re2_matchdata *m = unwrap_re2_matchdata(self);
  re2_pattern *p = unwrap_re2_regexp(m->regexp);

  const auto& groups = p->pattern->NamedCapturingGroups();
  VALUE result = rb_hash_new();

  for (const auto& group : groups) {
    VALUE key = rb_utf8_str_new(group.first.data(), group.first.size());
    if (symbolize) {
      key = rb_str_intern(key);
    }
    rb_hash_aset(result, key, re2_matchdata_nth_match(group.second, self));
  }

  return result;
}

/*
 * Returns an array of names of named capturing groups. Names are returned in
 * alphabetical order rather than definition order, as RE2 stores named groups
 * internally in a sorted map.
 *
 * Note RE2 stores capturing group names as UTF-8, even if the {RE2::Regexp}
 * sets the `:utf8` option to false so strings will always be returned in
 * UTF-8.
 *
 * @return [Array<String>] an array of names of named capturing groups
 * @example
 *   m = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').partial_match('123 abc')
 *   m.names #=> ["letters", "numbers"]
 */
static VALUE re2_matchdata_names(const VALUE self) {
  re2_matchdata *m = unwrap_re2_matchdata(self);

  return re2_regexp_names(m->regexp);
}

/*
 * Returns an array of match values at the given indices or names.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @overload values_at(*indexes)
 *   @param [Integer, String, Symbol] indexes the indices or names of
 *     the matches to fetch
 *   @return [Array<String, nil>] the values at the given indices or names
 *   @example
 *     m = RE2::Regexp.new('(?P<a>\d+) (?P<b>\d+)').partial_match("123 456")
 *     m.values_at(1, 2)   #=> ["123", "456"]
 *     m.values_at(:a, :b) #=> ["123", "456"]
 *     m.values_at(1, :b)  #=> ["123", "456"]
 */
static VALUE re2_matchdata_values_at(int argc, VALUE *argv, const VALUE self) {
  unwrap_re2_matchdata(self);

  VALUE result = rb_ary_new2(argc);

  for (int i = 0; i < argc; ++i) {
    VALUE idx = argv[i];

    if (TYPE(idx) == T_STRING || SYMBOL_P(idx)) {
      rb_ary_push(result, re2_matchdata_named_match(group_name(idx), self));
    } else {
      rb_ary_push(result, re2_matchdata_nth_match(NUM2INT(idx), self));
    }
  }

  return result;
}

static VALUE re2_matchdata_initialize_copy(VALUE self, VALUE other) {
  if (self == other) return self;

  re2_matchdata *self_m;
  re2_matchdata *other_m = unwrap_re2_matchdata(other);

  TypedData_Get_Struct(self, re2_matchdata, &re2_matchdata_data_type, self_m);

  re2_match_range *matches = ALLOC_N(re2_match_range, other_m->number_of_matches);
  for (int i = 0; i < other_m->number_of_matches; ++i) {
    matches[i] = other_m->matches[i];
  }

  xfree(self_m->matches);
  self_m->matches = matches;
  self_m->number_of_matches = other_m->number_of_matches;
  RB_OBJ_WRITE(self, &self_m->regexp, other_m->regexp);
  RB_OBJ_WRITE(self, &self_m->text, other_m->text);

  return self;
}

/*
 * Shorthand to compile a new {RE2::Regexp}.
 *
 * @see RE2::Regexp#initialize
 */
static VALUE re2_re2(int argc, VALUE *argv, VALUE) {
  return rb_class_new_instance(argc, argv, re2_cRegexp);
}

/*
 * Returns a new {RE2::Regexp} object with a compiled version of
 * `pattern` stored inside.
 *
 * @overload initialize(pattern)
 *   Returns a new {RE2::Regexp} object with a compiled version of
 *   `pattern` stored inside with the default options.
 *
 *   @param [String] pattern the pattern to compile
 *   @return [RE2::Regexp] a {RE2::Regexp} with the specified pattern
 *   @raise [TypeError] if the given pattern can't be coerced to a `String`
 *   @raise [NoMemoryError] if memory could not be allocated for the compiled
 *     pattern
 *
 * @overload initialize(pattern, options)
 *   Returns a new {RE2::Regexp} object with a compiled version of
 *   `pattern` stored inside with the specified options.
 *
 *   @param [String] pattern the pattern to compile
 *   @param [Hash] options the options with which to compile the pattern
 *   @option options [Boolean] :utf8 (true) text and pattern are UTF-8; otherwise Latin-1
 *   @option options [Boolean] :posix_syntax (false) restrict regexps to POSIX egrep syntax
 *   @option options [Boolean] :longest_match (false) search for longest match, not first match
 *   @option options [Boolean] :log_errors (true) log syntax and execution errors to ERROR
 *   @option options [Integer] :max_mem approx. max memory footprint of RE2
 *   @option options [Boolean] :literal (false) interpret string as literal, not regexp
 *   @option options [Boolean] :never_nl (false) never match `\n`, even if it is in regexp
 *   @option options [Boolean] :case_sensitive (true) match is case-sensitive (regexp can override with `(?i)` unless in `posix_syntax` mode)
 *   @option options [Boolean] :perl_classes (false) allow Perl's `\d` `\s` `\w` `\D` `\S` `\W` when in `posix_syntax` mode
 *   @option options [Boolean] :word_boundary (false) allow `\b` `\B` (word boundary and not) when in `posix_syntax` mode
 *   @option options [Boolean] :one_line (false) `^` and `$` only match beginning and end of text when in `posix_syntax` mode
 *   @return [RE2::Regexp] a {RE2::Regexp} with the specified pattern and options
 *   @raise [TypeError] if the given pattern can't be coerced to a `String`
 *   @raise [NoMemoryError] if memory could not be allocated for the compiled pattern
 */
static VALUE re2_regexp_initialize(int argc, VALUE *argv, VALUE self) {
  VALUE pattern, options;
  re2_pattern *p;

  rb_scan_args(argc, argv, "11", &pattern, &options);

  /* Ensure pattern is a string. */
  StringValue(pattern);

  TypedData_Get_Struct(self, re2_pattern, &re2_regexp_data_type, p);

  RE2::Options re2_options;

  if (RTEST(options)) {
    parse_re2_options(&re2_options, options);
  }

  rb_check_frozen(self);

  p->pattern = new(std::nothrow) RE2(
      re2::StringPiece(RSTRING_PTR(pattern), RSTRING_LEN(pattern)), re2_options);

  if (p->pattern == nullptr) {
    rb_raise(rb_eNoMemError, "not enough memory to allocate RE2 object");
  }
  rb_gc_adjust_memory_usage(re2_pattern_memsize(p->pattern));

  rb_obj_freeze(self);

  return self;
}

static VALUE re2_regexp_initialize_copy(VALUE self, VALUE other) {
  re2_pattern *self_p;
  re2_pattern *other_p = unwrap_re2_regexp(other);

  TypedData_Get_Struct(self, re2_pattern, &re2_regexp_data_type, self_p);

  rb_check_frozen(self);

  if (self_p->pattern) {
    rb_gc_adjust_memory_usage(-re2_pattern_memsize(self_p->pattern));
    delete self_p->pattern;
    self_p->pattern = nullptr;
  }

  self_p->pattern = new(std::nothrow) RE2(other_p->pattern->pattern(),
                                          other_p->pattern->options());
  if (self_p->pattern == nullptr) {
    rb_raise(rb_eNoMemError, "not enough memory to allocate RE2 object");
  }
  rb_gc_adjust_memory_usage(re2_pattern_memsize(self_p->pattern));

  rb_obj_freeze(self);

  return self;
}

/*
 * Returns a printable version of the regular expression.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is
 * undefined).
 *
 * @return [String] a printable version of the regular expression
 * @example
 *   re2 = RE2::Regexp.new("woo?")
 *   re2.inspect #=> "#<RE2::Regexp /woo?/>"
 */
static VALUE re2_regexp_inspect(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  std::ostringstream output;

  output << "#<RE2::Regexp /" << p->pattern->pattern() << "/>";

  return encoded_str_new(output.str().data(), output.str().length(),
      p->pattern->options().encoding());
}

/*
 * Returns a string version of the regular expression.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @return [String] a string version of the regular expression
 * @example
 *   re2 = RE2::Regexp.new("woo?")
 *   re2.to_s #=> "woo?"
 */
static VALUE re2_regexp_to_s(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return encoded_str_new(p->pattern->pattern().data(),
      p->pattern->pattern().size(),
      p->pattern->options().encoding());
}

/*
 * Returns whether or not the regular expression was compiled successfully.
 *
 * @return [Boolean] whether or not compilation was successful
 * @example
 *   re2 = RE2::Regexp.new("woo?")
 *   re2.ok? #=> true
 */
static VALUE re2_regexp_ok(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->ok());
}

/*
 * Returns whether or not the regular expression was compiled with the `utf8`
 * option set to `true`.
 *
 * @return [Boolean] the `utf8` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", utf8: true)
 *   re2.utf8? #=> true
 */
static VALUE re2_regexp_utf8(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().encoding() == RE2::Options::EncodingUTF8);
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `posix_syntax` option set to `true`.
 *
 * @return [Boolean] the `posix_syntax` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", posix_syntax: true)
 *   re2.posix_syntax? #=> true
 */
static VALUE re2_regexp_posix_syntax(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().posix_syntax());
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `longest_match` option set to `true`.
 *
 * @return [Boolean] the `longest_match` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", longest_match: true)
 *   re2.longest_match? #=> true
 */
static VALUE re2_regexp_longest_match(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().longest_match());
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `log_errors` option set to `true`.
 *
 * @return [Boolean] the `log_errors` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", log_errors: true)
 *   re2.log_errors? #=> true
 */
static VALUE re2_regexp_log_errors(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().log_errors());
}

/*
 * Returns the `max_mem` setting for the regular expression.
 *
 * @return [Integer] the `max_mem` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", max_mem: 1024)
 *   re2.max_mem #=> 1024
 */
static VALUE re2_regexp_max_mem(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return INT2FIX(p->pattern->options().max_mem());
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `literal` option set to `true`.
 *
 * @return [Boolean] the `literal` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", literal: true)
 *   re2.literal? #=> true
 */
static VALUE re2_regexp_literal(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().literal());
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `never_nl` option set to `true`.
 *
 * @return [Boolean] the `never_nl` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", never_nl: true)
 *   re2.never_nl? #=> true
 */
static VALUE re2_regexp_never_nl(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().never_nl());
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `case_sensitive` option set to `true`.
 *
 * @return [Boolean] the `case_sensitive` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", case_sensitive: true)
 *   re2.case_sensitive? #=> true
 */
static VALUE re2_regexp_case_sensitive(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().case_sensitive());
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `case_sensitive` option set to `false`.
 *
 * @return [Boolean] the inverse of the `case_sensitive` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", case_sensitive: true)
 *   re2.case_insensitive? #=> false
 *   re2.casefold?         #=> false
 */
static VALUE re2_regexp_case_insensitive(const VALUE self) {
  return BOOL2RUBY(re2_regexp_case_sensitive(self) != Qtrue);
}

/*
 * Returns whether or not the regular expression was compiled with the
 * perl_classes option set to `true`.
 *
 * @return [Boolean] the `perl_classes` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", perl_classes: true)
 *   re2.perl_classes? #=> true
 */
static VALUE re2_regexp_perl_classes(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().perl_classes());
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `word_boundary` option set to `true`.
 *
 * @return [Boolean] the `word_boundary` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", word_boundary: true)
 *   re2.word_boundary? #=> true
 */
static VALUE re2_regexp_word_boundary(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().word_boundary());
}

/*
 * Returns whether or not the regular expression was compiled with the
 * `one_line` option set to `true`.
 *
 * @return [Boolean] the `one_line` option
 * @example
 *   re2 = RE2::Regexp.new("woo?", one_line: true)
 *   re2.one_line? #=> true
 */
static VALUE re2_regexp_one_line(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return BOOL2RUBY(p->pattern->options().one_line());
}

/*
 * If the {RE2::Regexp} could not be created properly, returns an error string
 * otherwise returns `nil`.
 *
 * @return [String, nil] the error string or `nil`
 */
static VALUE re2_regexp_error(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  if (p->pattern->ok()) {
    return Qnil;
  } else {
    return rb_str_new(p->pattern->error().data(), p->pattern->error().size());
  }
}

/*
 * If the {RE2::Regexp} could not be created properly, returns
 * the offending portion of the regexp otherwise returns `nil`.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @return [String, nil] the offending portion of the regexp or `nil`
 */
static VALUE re2_regexp_error_arg(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  if (p->pattern->ok()) {
    return Qnil;
  } else {
    return encoded_str_new(p->pattern->error_arg().data(),
        p->pattern->error_arg().size(),
        p->pattern->options().encoding());
  }
}

/*
 * Returns the program size, a very approximate measure
 * of a regexp's "cost". Larger numbers are more expensive
 * than smaller numbers.
 *
 * @return [Integer] the regexp "cost"
 */
static VALUE re2_regexp_program_size(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return INT2FIX(p->pattern->ProgramSize());
}

/*
 * Returns a hash of the options currently set for the {RE2::Regexp}.
 *
 * @return [Hash] the options
 */
static VALUE re2_regexp_options(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);
  VALUE options = rb_hash_new();

  rb_hash_aset(options, ID2SYM(id_utf8),
      BOOL2RUBY(p->pattern->options().encoding() == RE2::Options::EncodingUTF8));

  rb_hash_aset(options, ID2SYM(id_posix_syntax),
      BOOL2RUBY(p->pattern->options().posix_syntax()));

  rb_hash_aset(options, ID2SYM(id_longest_match),
      BOOL2RUBY(p->pattern->options().longest_match()));

  rb_hash_aset(options, ID2SYM(id_log_errors),
      BOOL2RUBY(p->pattern->options().log_errors()));

  rb_hash_aset(options, ID2SYM(id_max_mem),
      INT2FIX(p->pattern->options().max_mem()));

  rb_hash_aset(options, ID2SYM(id_literal),
      BOOL2RUBY(p->pattern->options().literal()));

  rb_hash_aset(options, ID2SYM(id_never_nl),
      BOOL2RUBY(p->pattern->options().never_nl()));

  rb_hash_aset(options, ID2SYM(id_case_sensitive),
      BOOL2RUBY(p->pattern->options().case_sensitive()));

  rb_hash_aset(options, ID2SYM(id_perl_classes),
      BOOL2RUBY(p->pattern->options().perl_classes()));

  rb_hash_aset(options, ID2SYM(id_word_boundary),
      BOOL2RUBY(p->pattern->options().word_boundary()));

  rb_hash_aset(options, ID2SYM(id_one_line),
      BOOL2RUBY(p->pattern->options().one_line()));

  /* This is a read-only hash after all... */
  rb_obj_freeze(options);

  return options;
}

/*
 * Returns the number of capturing subpatterns, or -1 if the regexp
 * wasn't valid on construction. The overall match (`$0`) does not
 * count: if the regexp is `"(a)(b)"`, returns 2.
 *
 * @return [Integer] the number of capturing subpatterns
 */
static VALUE re2_regexp_number_of_capturing_groups(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);

  return INT2FIX(p->pattern->NumberOfCapturingGroups());
}

/*
 * Returns a hash of names to capturing indices of groups.
 *
 * Note RE2 stores capturing group names as UTF-8, even if the {RE2::Regexp}
 * sets the `:utf8` option to false so strings will always be returned in
 * UTF-8.
 *
 * @return [Hash] a hash of names to capturing indices
 */
static VALUE re2_regexp_named_capturing_groups(const VALUE self) {
  re2_pattern *p = unwrap_re2_regexp(self);
  const auto& groups = p->pattern->NamedCapturingGroups();
  VALUE capturing_groups = rb_hash_new();

  for (const auto& group : groups) {
    rb_hash_aset(capturing_groups,
        rb_utf8_str_new(group.first.data(), group.first.size()),
        INT2FIX(group.second));
  }

  return capturing_groups;
}

static VALUE re2_regexp_match_with(int argc, VALUE *argv, const VALUE self,
    bool predicate);

/*
 * General matching: match the pattern against the given `text` using
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L562-L588
 * `Match`} and return a {RE2::MatchData} instance with the specified number of
 * submatches (defaults to the total number of capturing groups) or a boolean
 * (if no submatches are required).
 *
 * The number of submatches has a significant impact on performance: requesting
 * one submatch is much faster than requesting more than one and requesting
 * zero submatches is faster still.
 *
 * @overload match(text)
 *   Returns a {RE2::MatchData} containing the matching pattern and all
 *   submatches resulting from looking for the regexp in `text` if the pattern
 *   contains capturing groups.
 *
 *   Returns either `true` or `false` indicating whether a successful match was
 *   made if the pattern contains no capturing groups.
 *
 *   @param [String, Symbol, nil] text the text to search; `nil` returns `nil`
 *   @return [RE2::MatchData, nil] if the pattern contains capturing groups
 *   @return [Boolean] if the pattern does not contain capturing groups
 *   @raise [NoMemoryError] if there was not enough memory to allocate the submatches
 *   @raise [TypeError] if given text that cannot be coerced to a `String`
 *   @example Matching with capturing groups
 *     r = RE2::Regexp.new('w(o)(o)')
 *     r.match('woo') #=> #<RE2::MatchData "woo" 1:"o" 2:"o">
 *   @example Matching without capturing groups
 *     r = RE2::Regexp.new('woo')
 *     r.match('woo') #=> true
 *
 * @overload match(text, options)
 *   See `match(text)` but with customisable offsets for starting and ending
 *   matches, optional anchoring to the start or both ends of the text and a
 *   specific number of submatches to extract (padded with `nil`s if
 *   necessary).
 *
 *   @param [String, Symbol, nil] text the text to search; `nil` returns `nil`
 *   @param [Hash] options the options with which to perform the match
 *   @option options [Integer] :startpos (0) offset at which to start matching
 *   @option options [Integer] :endpos offset at which to stop matching, defaults to the text length
 *   @option options [Symbol] :anchor (:unanchored) one of :unanchored, :anchor_start, :anchor_both to anchor the match
 *   @option options [Integer] :submatches how many submatches to extract (0 is
 *     fastest), defaults to the number of capturing groups
 *   @return [RE2::MatchData, nil] if extracting any submatches
 *   @return [Boolean] if not extracting any submatches
 *   @raise [ArgumentError] if given a negative number of submatches, invalid
 *     anchor or invalid startpos, endpos pair
 *   @raise [NoMemoryError] if there was not enough memory to allocate the matches
 *   @raise [TypeError] if given non-String text, non-numeric number of
 *     submatches, non-symbol anchor or non-hash options
 *   @raise [RE2::Regexp::UnsupportedError] if given an endpos argument on a
 *     version of RE2 that does not support it
 *   @example Matching with capturing groups
 *     r = RE2::Regexp.new('w(o)(o)')
 *     r.match('woo', submatches: 1) #=> #<RE2::MatchData "woo" 1:"o">
 *     r.match('woo', submatches: 3) #=> #<RE2::MatchData "woo" 1:"o" 2:"o" 3:nil>
 *     r.match('woot', anchor: :anchor_both, submatches: 0)
 *     #=> false
 *     r.match('woot', anchor: :anchor_start, submatches: 0)
 *     #=> true
 *   @example Matching without capturing groups
 *     r = RE2::Regexp.new('wo+')
 *     r.match('woot', anchor: :anchor_both)  #=> false
 *     r.match('woot', anchor: :anchor_start) #=> true
 *
 * @overload match(text, submatches)
 *   @deprecated Legacy syntax for matching against `text` with a specific
 *     number of submatches to extract. Use `match(text, submatches: n)` instead.
 *
 *   @param [String, Symbol, nil] text the text to search; `nil` returns `nil`
 *   @param [Integer] submatches the number of submatches to extract
 *   @return [RE2::MatchData, nil] if extracting any submatches
 *   @return [Boolean] if not extracting any submatches
 *   @raise [NoMemoryError] if there was not enough memory to allocate the submatches
 *   @raise [TypeError] if given non-numeric number of submatches
 *   @example
 *     r = RE2::Regexp.new('w(o)(o)')
 *     r.match('woo', 0) #=> true
 *     r.match('woo', 1) #=> #<RE2::MatchData "woo" 1:"o">
 *     r.match('woo', 2) #=> #<RE2::MatchData "woo" 1:"o" 2:"o">
 * @note The GVL is released while matching text of 4,096 bytes or more so,
 *   before Ruby 4.1, another thread must not call `String#-@` or
 *   `String#dedup` on a frozen string given to this method until it returns,
 *   see {file:README.md#Using_multiple_threads Using multiple threads}.
 */
static VALUE re2_regexp_match(int argc, VALUE *argv, const VALUE self) {
  return re2_regexp_match_with(argc, argv, self, false);
}

static VALUE re2_regexp_match_with(int argc, VALUE *argv, const VALUE self,
    bool predicate) {
  re2_pattern *p;
  VALUE text, options;

  rb_scan_args(argc, argv, "11", &text, &options);

  if (NIL_P(text)) {
    return Qnil;
  }
  if (SYMBOL_P(text)) {
    text = rb_sym2str(text);
  }

  /* Coerce and freeze text to prevent mutation. */
  StringValue(text);
  text = rb_str_new_frozen(text);

  p = unwrap_re2_regexp(self);

  int n;
  size_t startpos = 0;
  size_t endpos = RSTRING_LEN(text);
  RE2::Anchor anchor = RE2::UNANCHORED;

  if (RTEST(options)) {
    if (!predicate && RB_INTEGER_TYPE_P(options)) {
      n = NUM2INT(options);

      if (n < 0) {
        rb_raise(rb_eArgError, "number of matches should be >= 0");
      }
    } else {
      if (TYPE(options) != T_HASH) {
        options = rb_Hash(options);
      }

      VALUE endpos_option = rb_hash_aref(options, ID2SYM(id_endpos));
      if (!NIL_P(endpos_option)) {
#ifdef HAVE_ENDPOS_ARGUMENT
        ssize_t endpos_value = NUM2SSIZET(endpos_option);

        if (endpos_value < 0) {
          rb_raise(rb_eArgError, "endpos should be >= 0");
        }

        endpos = static_cast<size_t>(endpos_value);
#else
        rb_raise(re2_eRegexpUnsupportedError, "current version of RE2::Match() does not support endpos argument");
#endif
      }

      VALUE anchor_option = rb_hash_aref(options, ID2SYM(id_anchor));
      if (!NIL_P(anchor_option)) {
        Check_Type(anchor_option, T_SYMBOL);

        ID id_anchor_option = SYM2ID(anchor_option);
        if (id_anchor_option == id_unanchored) {
          anchor = RE2::UNANCHORED;
        } else if (id_anchor_option == id_anchor_start) {
          anchor = RE2::ANCHOR_START;
        } else if (id_anchor_option == id_anchor_both) {
          anchor = RE2::ANCHOR_BOTH;
        } else {
          rb_raise(rb_eArgError, "anchor should be one of: :unanchored, :anchor_start, :anchor_both");
        }
      }

      VALUE submatches_option = rb_hash_aref(options, ID2SYM(id_submatches));
      if (!NIL_P(submatches_option)) {
        n = NUM2INT(submatches_option);

        if (n < 0) {
          rb_raise(rb_eArgError, "number of matches should be >= 0");
        }
      } else {
        if (!p->pattern->ok()) {
          return Qnil;
        }

        n = p->pattern->NumberOfCapturingGroups();
      }

      VALUE startpos_option = rb_hash_aref(options, ID2SYM(id_startpos));
      if (!NIL_P(startpos_option)) {
        ssize_t startpos_value = NUM2SSIZET(startpos_option);

        if (startpos_value < 0) {
          rb_raise(rb_eArgError, "startpos should be >= 0");
        }

        startpos = static_cast<size_t>(startpos_value);
      }
    }
  } else {
    if (!p->pattern->ok()) {
      return Qnil;
    }

    n = p->pattern->NumberOfCapturingGroups();
  }

  if (predicate) {
    n = 0;
  }

  if (startpos > endpos) {
    rb_raise(rb_eArgError, "startpos should be <= endpos");
  }

#ifndef HAVE_ENDPOS_ARGUMENT
  /* Old RE2's Match() takes int startpos. Reject values that would overflow. */
  if (startpos > INT_MAX) {
    rb_raise(rb_eRangeError, "startpos should be <= %d", INT_MAX);
  }
#endif

  if (n == 0) {
    bool matched = re2_match_without_gvl(
        p->pattern, text, startpos, endpos, anchor, 0, 0);
    RB_GC_GUARD(text);

    return BOOL2RUBY(matched);
  } else {
    if (n == INT_MAX) {
      rb_raise(rb_eRangeError, "number of matches should be < %d", INT_MAX);
    }

    /* Because match returns the whole match as well. */
    n += 1;

    VALUE matches_buffer;
    re2::StringPiece *matches = ALLOCV_N(re2::StringPiece, matches_buffer, n);

    const char *text_ptr;
    bool matched = re2_match_without_gvl(
        p->pattern, text, startpos, endpos, anchor, matches, n, &text_ptr);
    RB_GC_GUARD(text);
    VALUE matchdata = Qnil;

    if (matched) {
      matchdata = re2_matchdata_new(self, text, matches, n, text_ptr);
    }

    ALLOCV_END(matches_buffer);

    return matchdata;
  }
}

/*
 * Returns true if the pattern matches any substring of the given text using
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L413-L427
 * `PartialMatch`}.
 *
 * @param [String, Symbol, nil] text the text to search; `nil` returns `false`
 * @return [Boolean] whether the match was successful
 * @raise [TypeError] if text cannot be coerced to a `String`
 * @note The GVL is released while matching text of 4,096 bytes or more so,
 *   before Ruby 4.1, another thread must not call `String#-@` or
 *   `String#dedup` on a frozen string given to this method until it returns,
 *   see {file:README.md#Using_multiple_threads Using multiple threads}.
 */
static VALUE re2_regexp_match_p(const VALUE self, VALUE text) {
  if (NIL_P(text)) {
    return Qfalse;
  }
  if (SYMBOL_P(text)) {
    text = rb_sym2str(text);
  }
  StringValue(text);

  re2_pattern *p = unwrap_re2_regexp(self);
  bool matched = re2_match_without_gvl(
      p->pattern, text, 0, RSTRING_LEN(text), RE2::UNANCHORED, 0, 0);

  return BOOL2RUBY(matched);
}

/*
 * Returns true if the pattern matches the given text, optionally limiting
 * where it can match in the same way as {#match}.
 *
 * @overload match?(text)
 *   Returns true if the pattern matches any substring of the given text.
 *
 *   @param [String, Symbol, nil] text the text to search; `nil` returns `false`
 *   @return [Boolean] whether the match was successful
 *   @raise [TypeError] if text cannot be coerced to a `String`
 *
 * @overload match?(text, options)
 *   Returns true if the pattern matches the given text between the given
 *   offsets and with the given anchoring.
 *
 *   @param [String, Symbol, nil] text the text to search; `nil` returns `false`
 *   @param [Hash] options the options with which to perform the match
 *   @option options [Integer] :startpos (0) offset at which to start matching
 *   @option options [Integer] :endpos offset at which to stop matching, defaults to the text length
 *   @option options [Symbol] :anchor (:unanchored) one of :unanchored, :anchor_start, :anchor_both to anchor the match
 *   @return [Boolean] whether the match was successful
 *   @raise [ArgumentError] if given an invalid anchor, a negative startpos or
 *     endpos or a startpos greater than the endpos
 *   @raise [TypeError] if text or the options cannot be coerced
 *   @raise [RE2::Regexp::UnsupportedError] if given an endpos argument on a
 *     version of RE2 that does not support it
 *   @example
 *     re = RE2::Regexp.new('\d+')
 *     re.match?("abc 123")                        #=> true
 *     re.match?("abc 123", endpos: 3)             #=> false
 *     re.match?("abc 123", anchor: :anchor_start) #=> false
 * @note The GVL is released while matching text of 4,096 bytes or more so,
 *   before Ruby 4.1, another thread must not call `String#-@` or
 *   `String#dedup` on a frozen string given to this method until it returns,
 *   see {file:README.md#Using_multiple_threads Using multiple threads}.
 */
static VALUE re2_regexp_match_p_with_options(int argc, VALUE *argv,
    const VALUE self) {
  rb_check_arity(argc, 1, 2);

  if (argc == 1 || !RTEST(argv[1])) {
    return re2_regexp_match_p(self, argv[0]);
  }

  return BOOL2RUBY(RTEST(re2_regexp_match_with(argc, argv, self, true)));
}

/*
 * Returns true if the pattern matches the given text using
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L376-L411
 * `FullMatch`}.
 *
 * @param [String, Symbol, nil] text the text to search; `nil` returns `false`
 * @return [Boolean] whether the match was successful
 * @raise [TypeError] if text cannot be coerced to a `String`
 * @note The GVL is released while matching text of 4,096 bytes or more so,
 *   before Ruby 4.1, another thread must not call `String#-@` or
 *   `String#dedup` on a frozen string given to this method until it returns,
 *   see {file:README.md#Using_multiple_threads Using multiple threads}.
 */
static VALUE re2_regexp_full_match_p(const VALUE self, VALUE text) {
  if (NIL_P(text)) {
    return Qfalse;
  }
  if (SYMBOL_P(text)) {
    text = rb_sym2str(text);
  }
  StringValue(text);

  re2_pattern *p = unwrap_re2_regexp(self);
  bool matched = re2_match_without_gvl(
      p->pattern, text, 0, RSTRING_LEN(text), RE2::ANCHOR_BOTH, 0, 0);

  return BOOL2RUBY(matched);
}

/*
 * Returns a {RE2::Scanner} for scanning the given text incrementally with
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L562-L588
 * `Match`}.
 *
 * @param [text] text the text to scan incrementally
 * @return [RE2::Scanner] an `Enumerable` {RE2::Scanner} object
 * @raise [TypeError] if `text` cannot be coerced to a `String`
 * @example
 *   c = RE2::Regexp.new('(\w+)').scan("Foo bar baz")
 *   #=> #<RE2::Scanner:0x0000000000000001>
 */
static VALUE re2_regexp_scan(const VALUE self, VALUE text) {
  StringValue(text);
  text = rb_str_new_frozen(text);

  re2_pattern *p = unwrap_re2_regexp(self);
  re2_scanner *c;
  VALUE scanner = TypedData_Make_Struct(re2_cScanner, re2_scanner,
      &re2_scanner_data_type, c);

  RB_OBJ_WRITE(scanner, &c->regexp, self);
  RB_OBJ_WRITE(scanner, &c->text, text);
  c->offset = 0;

  if (p->pattern->ok()) {
    c->number_of_capturing_groups = p->pattern->NumberOfCapturingGroups();
  } else {
    c->number_of_capturing_groups = 0;
  }

  c->eof = false;

  return scanner;
}

/*
 * Returns whether the underlying RE2 version supports passing an `endpos`
 * argument to
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L562-L588
 * Match}. If not, {RE2::Regexp#match} and {RE2::Regexp#match?} will raise an
 * error if attempting to pass an `endpos`.
 *
 * @return [Boolean] whether the underlying
 *   {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L562-L588
 *   Match} has an endpos argument
 */
static VALUE re2_regexp_match_has_endpos_argument_p(VALUE) {
#ifdef HAVE_ENDPOS_ARGUMENT
  return Qtrue;
#else
  return Qfalse;
#endif
}

/*
 * Returns a copy of `str` with the first occurrence `pattern` replaced with
 * `rewrite` using
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L465-L480
 * `Replace`}.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @param [String] str the string to modify
 * @param [String, RE2::Regexp] pattern a regexp matching text to be replaced
 * @param [String] rewrite the string to replace with
 * @return [String] the resulting string
 * @raise [TypeError] if the given rewrite or pattern (if not provided as a
 *   {RE2::Regexp}) cannot be coerced to `String`s
 * @example
 *   RE2.replace("hello there", "hello", "howdy") #=> "howdy there"
 *   re2 = RE2::Regexp.new("hel+o")
 *   RE2.replace("hello there", re2, "yo")        #=> "yo there"
 * @note The GVL is released while matching text of 4,096 bytes or more so,
 *   before Ruby 4.1, another thread must not call `String#-@` or
 *   `String#dedup` on a frozen string given to this method until it returns,
 *   see {file:README.md#Using_multiple_threads Using multiple threads}.
 */
static VALUE re2_replace(VALUE, VALUE str, VALUE pattern,
    VALUE rewrite) {
  re2_pattern *p = nullptr;

  /* Coerce and freeze all arguments before any C++ allocations so that any
   * Ruby exceptions (via longjmp) cannot bypass C++ destructors and leak
   * memory, and later coercions cannot mutate earlier strings.
   */
  StringValue(str);
  str = rb_str_new_frozen(str);
  VALUE safe_pattern = Qnil;
  if (rb_obj_is_kind_of(pattern, re2_cRegexp)) {
    p = unwrap_re2_regexp(pattern);
  } else {
    StringValue(pattern);
    safe_pattern = rb_str_no_gvl_safe_acquire(pattern);
  }
  StringValue(rewrite);
  VALUE safe_rewrite = rb_str_no_gvl_safe_acquire(rewrite);

  VALUE result = Qnil;
  int state;

  {
    /* Take a copy of str so it can be modified in-place by RE2::Replace. */
    std::string str_as_string(RSTRING_PTR(str), RSTRING_LEN(str));

    nogvl_replace_arg arg;
    arg.str = &str_as_string;
    if (p) {
      arg.pattern = p->pattern;
    } else {
      arg.pattern = nullptr;
      arg.string_pattern = re2::StringPiece(
          RSTRING_PTR(safe_pattern), RSTRING_LEN(safe_pattern));
    }
    arg.rewrite = re2::StringPiece(
        RSTRING_PTR(safe_rewrite), RSTRING_LEN(safe_rewrite));

    state = re2_protect_without_gvl(nogvl_replace, &arg,
        re2_hold_gvl(str));

    if (!state) {
      result = encoded_str_new(str_as_string.data(), str_as_string.size(),
          p ? p->pattern->options().encoding()
            : RE2::Options::EncodingUTF8);
    }
  }

  rb_str_no_gvl_safe_release(rewrite, safe_rewrite);
  RB_GC_GUARD(safe_rewrite);
  if (!p) {
    rb_str_no_gvl_safe_release(pattern, safe_pattern);
  }
  RB_GC_GUARD(safe_pattern);
  RB_GC_GUARD(pattern);

  if (state) {
    rb_jump_tag(state);
  }

  return result;
}

/*
 * Return a copy of `str` with `pattern` replaced by `rewrite` using
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L482-L497
 * `GlobalReplace`}.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @param [String] str the string to modify
 * @param [String, RE2::Regexp] pattern a regexp matching text to be replaced
 * @param [String] rewrite the string to replace with
 * @raise [TypeError] if the given rewrite or pattern (if not provided as a
 *   {RE2::Regexp}) cannot be coerced to `String`s
 * @return [String] the resulting string
 * @example
 *   re2 = RE2::Regexp.new("oo?")
 *   RE2.global_replace("whoops-doops", re2, "e") #=> "wheps-deps"
 *   RE2.global_replace("hello there", "e", "i")  #=> "hillo thiri"
 * @note The GVL is released while matching text of 4,096 bytes or more so,
 *   before Ruby 4.1, another thread must not call `String#-@` or
 *   `String#dedup` on a frozen string given to this method until it returns,
 *   see {file:README.md#Using_multiple_threads Using multiple threads}.
 */
static VALUE re2_global_replace(VALUE, VALUE str, VALUE pattern,
                               VALUE rewrite) {
  re2_pattern *p = nullptr;

  /* Coerce and freeze all arguments before any C++ allocations so that any
   * Ruby exceptions (via longjmp) cannot bypass C++ destructors and leak
   * memory, and later coercions cannot mutate earlier strings.
   */
  StringValue(str);
  str = rb_str_new_frozen(str);
  VALUE safe_pattern = Qnil;
  if (rb_obj_is_kind_of(pattern, re2_cRegexp)) {
    p = unwrap_re2_regexp(pattern);
  } else {
    StringValue(pattern);
    safe_pattern = rb_str_no_gvl_safe_acquire(pattern);
  }
  StringValue(rewrite);
  VALUE safe_rewrite = rb_str_no_gvl_safe_acquire(rewrite);

  VALUE result = Qnil;
  int state;

  {
    /* Take a copy of str so it can be modified in-place by
     * RE2::GlobalReplace.
     */
    std::string str_as_string(RSTRING_PTR(str), RSTRING_LEN(str));

    nogvl_replace_arg arg;
    arg.str = &str_as_string;
    if (p) {
      arg.pattern = p->pattern;
    } else {
      arg.pattern = nullptr;
      arg.string_pattern = re2::StringPiece(
          RSTRING_PTR(safe_pattern), RSTRING_LEN(safe_pattern));
    }
    arg.rewrite = re2::StringPiece(
        RSTRING_PTR(safe_rewrite), RSTRING_LEN(safe_rewrite));

    state = re2_protect_without_gvl(nogvl_global_replace, &arg,
        re2_hold_gvl(str));

    if (!state) {
      result = encoded_str_new(str_as_string.data(), str_as_string.size(),
          p ? p->pattern->options().encoding()
            : RE2::Options::EncodingUTF8);
    }
  }

  rb_str_no_gvl_safe_release(rewrite, safe_rewrite);
  RB_GC_GUARD(safe_rewrite);
  if (!p) {
    rb_str_no_gvl_safe_release(pattern, safe_pattern);
  }
  RB_GC_GUARD(safe_pattern);
  RB_GC_GUARD(pattern);

  if (state) {
    rb_jump_tag(state);
  }

  return result;
}

/*
 * If `pattern` matches `text`, returns a copy of `rewrite` with substitutions
 * using
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L499-L510
 * `Extract`}. Non-matching portions of `text` are ignored.
 *
 * Note RE2 only supports UTF-8 and ISO-8859-1 encoding so strings will be
 * returned in UTF-8 by default or ISO-8859-1 if the `:utf8` option for the
 * {RE2::Regexp} is set to `false` (any other encoding's behaviour is undefined).
 *
 * @param [String] text the string from which to extract
 * @param [String, RE2::Regexp] pattern a regexp matching the text
 * @param [String] rewrite the rewrite string with `\1`-style substitutions
 * @return [String, nil] the extracted string on a successful match or nil if
 *   there is no match
 * @raise [TypeError] if the given rewrite or pattern (if not provided as a
 *   {RE2::Regexp}) cannot be coerced to `String`s
 * @example
 *   RE2.extract("alice@example.com", '(\w+)@(\w+)', '\2-\1')
 *   #=> "example-alice"
 *   RE2.extract("no match", '(\d+)', '\1') #=> nil
 * @note The GVL is released while matching text of 4,096 bytes or more so,
 *   before Ruby 4.1, another thread must not call `String#-@` or
 *   `String#dedup` on a frozen string given to this method until it returns,
 *   see {file:README.md#Using_multiple_threads Using multiple threads}.
 */
static VALUE re2_extract(VALUE, VALUE text, VALUE pattern,
    VALUE rewrite) {
  re2_pattern *p = nullptr;

  /* Coerce and freeze all arguments before any C++ allocations so that any
   * Ruby exceptions (via longjmp) cannot bypass C++ destructors and leak
   * memory, and later coercions cannot mutate earlier strings.
   */
  StringValue(text);
  VALUE safe_text = rb_str_no_gvl_safe_acquire(text);
  VALUE safe_pattern = Qnil;
  if (rb_obj_is_kind_of(pattern, re2_cRegexp)) {
    p = unwrap_re2_regexp(pattern);
  } else {
    StringValue(pattern);
    safe_pattern = rb_str_no_gvl_safe_acquire(pattern);
  }
  StringValue(rewrite);
  VALUE safe_rewrite = rb_str_no_gvl_safe_acquire(rewrite);

  VALUE result = Qnil;
  int state;

  {
    std::string out;

    nogvl_extract_arg arg;
    arg.text = re2::StringPiece(
        RSTRING_PTR(safe_text), RSTRING_LEN(safe_text));
    if (p) {
      arg.pattern = p->pattern;
    } else {
      arg.pattern = nullptr;
      arg.string_pattern = re2::StringPiece(
          RSTRING_PTR(safe_pattern), RSTRING_LEN(safe_pattern));
    }
    arg.rewrite = re2::StringPiece(
        RSTRING_PTR(safe_rewrite), RSTRING_LEN(safe_rewrite));
    arg.out = &out;
    arg.extracted = false;

    state = re2_protect_without_gvl(nogvl_extract, &arg,
        re2_hold_gvl(safe_text));

    if (!state && arg.extracted) {
      result = encoded_str_new(out.data(), out.size(),
          p ? p->pattern->options().encoding()
            : RE2::Options::EncodingUTF8);
    }
  }

  rb_str_no_gvl_safe_release(text, safe_text);
  RB_GC_GUARD(safe_text);
  rb_str_no_gvl_safe_release(rewrite, safe_rewrite);
  RB_GC_GUARD(safe_rewrite);
  if (!p) {
    rb_str_no_gvl_safe_release(pattern, safe_pattern);
  }
  RB_GC_GUARD(safe_pattern);
  RB_GC_GUARD(pattern);

  if (state) {
    rb_jump_tag(state);
  }

  return result;
}

/*
 * Returns a version of `str` with all potentially meaningful regexp characters
 * escaped using
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/re2.h#L512-L518
 * `QuoteMeta`}. The returned string, used as a regular expression, will
 * exactly match the original string.
 *
 * @param [String] unquoted the unquoted string
 * @raise [TypeError] if the given unquoted string cannot be coerced to a `String`
 * @return [String] the escaped string
 * @example
 *   RE2.escape("1.5-2.0?")         #=> "1\\.5\\-2\\.0\\?"
 *   RE2.quote("1.5-2.0?")          #=> "1\\.5\\-2\\.0\\?"
 *   RE2::Regexp.escape("1.5-2.0?") #=> "1\\.5\\-2\\.0\\?"
 *   RE2::Regexp.quote("1.5-2.0?")  #=> "1\\.5\\-2\\.0\\?"
 */
static VALUE re2_escape(VALUE, VALUE unquoted) {
  StringValue(unquoted);

  std::string quoted_string = RE2::QuoteMeta(
      re2::StringPiece(RSTRING_PTR(unquoted), RSTRING_LEN(unquoted)));

  return rb_str_new(quoted_string.data(), quoted_string.size());
}

static void re2_set_free(void *ptr) {
  re2_set *s = static_cast<re2_set *>(ptr);
  if (s->set) {
    delete s->set;
  }
  xfree(s);
}

static size_t re2_set_memsize(const void *ptr) {
  const re2_set *s = static_cast<const re2_set *>(ptr);
  size_t size = sizeof(*s);
  if (s->set) {
    size += sizeof(*s->set);
  }

  return size;
}

static const rb_data_type_t re2_set_data_type = {
  "RE2::Set",
  {
    0,
    re2_set_free,
    re2_set_memsize,
  },
  0,
  0,
  // IMPORTANT: WB_PROTECTED objects must only use the RB_OBJ_WRITE()
  // macro to update VALUE references, as to trigger write barriers.
  RUBY_TYPED_FREE_IMMEDIATELY | RUBY_TYPED_WB_PROTECTED | RUBY_TYPED_FROZEN_SHAREABLE
};

static re2_set *unwrap_re2_set(VALUE self) {
  re2_set *s;
  TypedData_Get_Struct(self, re2_set, &re2_set_data_type, s);
  if (!s->set) {
    rb_raise(rb_eTypeError, "uninitialized RE2::Set");
  }
  return s;
}

static VALUE re2_set_allocate(VALUE klass) {
  re2_set *s;
  VALUE result = TypedData_Make_Struct(klass, re2_set, &re2_set_data_type, s);

  return result;
}

static VALUE re2_set_initialize_copy(VALUE, VALUE) {
  rb_raise(rb_eTypeError, "cannot copy RE2::Set");
}

/*
 * Returns a new {RE2::Set} object, a collection of patterns that can be
 * searched for simultaneously.
 *
 * @return [RE2::Set]
 *
 * @overload initialize
 *   Returns a new {RE2::Set} object for unanchored patterns with the default
 *   options.
 *
 *   @raise [NoMemoryError] if memory could not be allocated for the compiled pattern
 *   @return [RE2::Set]
 *
 * @overload initialize(anchor)
 *   Returns a new {RE2::Set} object for the specified anchor with the default
 *   options.
 *
 *   @param [Symbol] anchor one of `:unanchored`, `:anchor_start`, `:anchor_both`
 *   @raise [ArgumentError] if anchor is not `:unanchored`, `:anchor_start` or `:anchor_both`
 *   @raise [NoMemoryError] if memory could not be allocated for the compiled pattern
 *
 * @overload initialize(anchor, options)
 *   Returns a new {RE2::Set} object with the specified options.
 *
 *   @param [Symbol] anchor one of `:unanchored`, `:anchor_start`, `:anchor_both`
 *   @param [Hash] options the options with which to compile the pattern
 *   @option options [Boolean] :utf8 (true) text and pattern are UTF-8; otherwise Latin-1
 *   @option options [Boolean] :posix_syntax (false) restrict regexps to POSIX egrep syntax
 *   @option options [Boolean] :longest_match (false) search for longest match, not first match
 *   @option options [Boolean] :log_errors (true) log syntax and execution errors to ERROR
 *   @option options [Integer] :max_mem approx. max memory footprint of RE2
 *   @option options [Boolean] :literal (false) interpret string as literal, not regexp
 *   @option options [Boolean] :never_nl (false) never match `\n`, even if it is in regexp
 *   @option options [Boolean] :case_sensitive (true) match is case-sensitive (regexp can override with `(?i)` unless in `posix_syntax` mode)
 *   @option options [Boolean] :perl_classes (false) allow Perl's `\d` `\s` `\w` `\D` `\S` `\W` when in `posix_syntax` mode
 *   @option options [Boolean] :word_boundary (false) allow `\b` `\B` (word boundary and not) when in `posix_syntax` mode
 *   @option options [Boolean] :one_line (false) `^` and `$` only match beginning and end of text when in `posix_syntax` mode
 *   @return [RE2::Set] a {RE2::Set} with the specified anchor and options
 *   @raise [ArgumentError] if `anchor` is not one of the accepted choices
 *   @raise [NoMemoryError] if memory could not be allocated for the compiled pattern
 */
static VALUE re2_set_initialize(int argc, VALUE *argv, VALUE self) {
  VALUE anchor, options;
  re2_set *s;

  rb_scan_args(argc, argv, "02", &anchor, &options);
  TypedData_Get_Struct(self, re2_set, &re2_set_data_type, s);

  RE2::Anchor re2_anchor = RE2::UNANCHORED;

  if (!NIL_P(anchor)) {
    Check_Type(anchor, T_SYMBOL);
    ID id_anchor_arg = SYM2ID(anchor);
    if (id_anchor_arg == id_unanchored) {
      re2_anchor = RE2::UNANCHORED;
    } else if (id_anchor_arg == id_anchor_start) {
      re2_anchor = RE2::ANCHOR_START;
    } else if (id_anchor_arg == id_anchor_both) {
      re2_anchor = RE2::ANCHOR_BOTH;
    } else {
      rb_raise(rb_eArgError, "anchor should be one of: :unanchored, :anchor_start, :anchor_both");
    }
  }

  RE2::Options re2_options;

  if (RTEST(options)) {
    parse_re2_options(&re2_options, options);
  }

  rb_check_frozen(self);

  /* Prevent re-initialisation: #match releases the GVL while holding a
   * pointer to s->set, so replacing s->set from another thread would free
   * the object out from under a concurrent match.
   */
  if (s->set) {
    rb_raise(rb_eTypeError, "already initialized RE2::Set");
  }

  s->set = new(std::nothrow) RE2::Set(re2_options, re2_anchor);
  if (s->set == nullptr) {
    rb_raise(rb_eNoMemError, "not enough memory to allocate RE2::Set object");
  }

  return self;
}

/*
 * Adds a pattern to the set. Returns the index that will identify the pattern
 * in the output of {RE2::Set#match}. Cannot be called after {RE2::Set#compile}
 * has been called.
 *
 * @param [String] pattern the regex pattern
 * @return [Integer] the index of the pattern in the set
 * @raise [ArgumentError] if called after compile or the pattern is rejected
 * @example
 *   set = RE2::Set.new
 *   set.add("abc") #=> 0
 *   set.add("def") #=> 1
 */
static VALUE re2_set_add(VALUE self, VALUE pattern) {
  StringValue(pattern);

  re2_set *s = unwrap_re2_set(self);
  rb_check_frozen(self);

  int index;
  VALUE msg = rb_str_new_cstr("str rejected by RE2::Set->Add(): ");

  {
    std::string err;
    index = s->set->Add(
        re2::StringPiece(RSTRING_PTR(pattern), RSTRING_LEN(pattern)), &err);
    rb_str_cat(msg, err.data(), err.size());
  }

  if (index < 0) {
    rb_exc_raise(rb_exc_new_str(rb_eArgError, msg));
  }

  return INT2FIX(index);
}

/*
 * Compiles a {RE2::Set} so it can be used to match against. Must be called
 * after {RE2::Set#add} and before {RE2::Set#match}.
 *
 * @return [Boolean] whether compilation was a success
 * @example
 *   set = RE2::Set.new
 *   set.add("abc")
 *   set.compile #=> true
 */
static VALUE re2_set_compile(VALUE self) {
  re2_set *s = unwrap_re2_set(self);
  rb_check_frozen(self);

  bool compiled = s->set->Compile();

  if (compiled) {
    s->compiled = true;
    rb_obj_freeze(self);
  }

  return BOOL2RUBY(compiled);
}

/*
 * Returns the size of the {RE2::Set}.
 *
 * @return [Integer] the number of patterns in the set
 * @example
 *   set = RE2::Set.new
 *   set.add("abc")
 *   set.size #=> 1
 */
static VALUE re2_set_size(VALUE self) {
#ifdef HAVE_SET_SIZE
  re2_set *s = unwrap_re2_set(self);

  return INT2FIX(s->set->Size());
#else
  rb_raise(re2_eSetUnsupportedError, "current version of RE2::Set does not have Size method");
#endif
}

/*
 * Returns whether the underlying RE2 version outputs error information from
 * {https://github.com/google/re2/blob/bc0faab533e2b27b85b8ad312abf061e33ed6b5d/re2/set.h#L62-L65
 * `RE2::Set::Match`}. If not, {RE2::Set#match} will raise an error if attempting to set
 * its `:exception` option to `true`.
 *
 * @return [Boolean] whether the underlying RE2 outputs error information from {RE2::Set} matches
 */
static VALUE re2_set_match_raises_errors_p(VALUE) {
#ifdef HAVE_ERROR_INFO_ARGUMENT
  return Qtrue;
#else
  return Qfalse;
#endif
}

/*
 * Returns whether the underlying RE2 version has a Set::Size method.
 *
 * @return [Boolean] whether the underlying RE2 has a Set::Size method
 */
static VALUE re2_set_size_p(VALUE) {
#ifdef HAVE_SET_SIZE
  return Qtrue;
#else
  return Qfalse;
#endif
}

/*
 * Matches the given text against patterns in the set, returning an array of
 * integer indices of the matching patterns if matched or an empty array if
 * there are no matches.
 *
 * @return [Array<Integer>]
 *
 * @overload match(str)
 *   Returns an array of integer indices of patterns matching the given string
 *   (if any). Raises exceptions if there are any errors while matching.
 *
 *   @param [String] str the text to match against
 *   @return [Array<Integer>] the indices of matching regexps
 *   @raise [MatchError] if an error occurs while matching
 *   @raise [UnsupportedError] if the underlying version of RE2 does not output error information
 *   @example
 *     set = RE2::Set.new
 *     set.add("abc")
 *     set.add("def")
 *     set.compile
 *     set.match("abcdef") #=> [0, 1]
 *
 * @overload match(str, options)
 *   Returns an array of integer indices of patterns matching the given string
 *   (if any). Raises exceptions if there are any errors while matching and the
 *   `:exception` option is set to true.
 *
 *   @param [String] str the text to match against
 *   @param [Hash] options the options with which to match
 *   @option options [Boolean] :exception (true) whether to raise exceptions with RE2's error information (not supported on ABI version 0 of RE2)
 *   @return [Array<Integer>] the indices of matching regexps
 *   @raise [MatchError] if an error occurs while matching
 *   @raise [UnsupportedError] if the underlying version of RE2 does not output error information
 *   @example
 *     set = RE2::Set.new
 *     set.add("abc")
 *     set.add("def")
 *     set.compile
 *     set.match("abcdef", exception: true) #=> [0, 1]
 * @note The GVL is released while matching text of 4,096 bytes or more so,
 *   before Ruby 4.1, another thread must not call `String#-@` or
 *   `String#dedup` on a frozen string given to this method until it returns,
 *   see {file:README.md#Using_multiple_threads Using multiple threads}.
 */
static VALUE re2_set_match(int argc, VALUE *argv, const VALUE self) {
  VALUE str, options;
  bool raise_exception = true;
  rb_scan_args(argc, argv, "11", &str, &options);

  StringValue(str);

  re2_set *s = unwrap_re2_set(self);

  if (RTEST(options)) {
    Check_Type(options, T_HASH);

    VALUE exception_option = rb_hash_aref(options, ID2SYM(id_exception));
    if (!NIL_P(exception_option)) {
      raise_exception = RTEST(exception_option);
    }
  }

  if (raise_exception) {
#ifdef HAVE_ERROR_INFO_ARGUMENT
    /* RE2::Set::Match dereferences a null program after a failed Compile. */
    if (!s->compiled) {
      rb_raise(re2_eSetMatchError, "#match must not be called before #compile");
    }
#else
    rb_raise(re2_eSetUnsupportedError, "current version of RE2::Set::Match() does not output error information, :exception option can only be set to false");
#endif
  } else if (!s->compiled) {
    return rb_ary_new();
  }

  bool hold_gvl = re2_hold_gvl(str);
  VALUE safe_str = hold_gvl ? str : rb_str_no_gvl_safe_acquire(str);
#ifdef HAVE_ERROR_INFO_ARGUMENT
  RE2::Set::ErrorInfo e;
#endif
  VALUE result = Qnil;
  int state;

  {
    std::vector<int> v;

    nogvl_set_match_arg arg;
    arg.set = s->set;
    arg.text = re2::StringPiece(
        RSTRING_PTR(safe_str), RSTRING_LEN(safe_str));
    arg.v = &v;
#ifdef HAVE_ERROR_INFO_ARGUMENT
    arg.error_info = raise_exception ? &e : nullptr;
#endif

    state = re2_protect_without_gvl(nogvl_set_match, &arg, hold_gvl);

    if (!state) {
      result = rb_ary_new2(v.size());

      for (int index : v) {
        rb_ary_push(result, INT2FIX(index));
      }
    }
  }

  if (!hold_gvl) {
    rb_str_no_gvl_safe_release(str, safe_str);
  }
  RB_GC_GUARD(safe_str);

  if (state) {
    rb_jump_tag(state);
  }

#ifdef HAVE_ERROR_INFO_ARGUMENT
  if (raise_exception) {
    switch (e.kind) {
      case RE2::Set::kNoError:
        break;
      case RE2::Set::kNotCompiled:
        rb_raise(re2_eSetMatchError, "#match must not be called before #compile");
      case RE2::Set::kOutOfMemory:
        rb_raise(re2_eSetMatchError, "The DFA ran out of memory");
      case RE2::Set::kInconsistent:
        rb_raise(re2_eSetMatchError, "RE2::Prog internal error");
      default:  // Just in case a future version of libre2 adds new ErrorKinds
        rb_raise(re2_eSetMatchError, "Unknown RE2::Set::ErrorKind: %d", e.kind);
    }
  }
#endif

  return result;
}

extern "C" void Init_re2(void) {
  rb_ext_ractor_safe(true);

  re2_mRE2 = rb_define_module("RE2");
  re2_cRegexp = rb_define_class_under(re2_mRE2, "Regexp", rb_cObject);
  re2_eRegexpUnsupportedError = rb_define_class_under(re2_cRegexp,
      "UnsupportedError", rb_const_get(rb_cObject, rb_intern("StandardError")));
  re2_cMatchData = rb_define_class_under(re2_mRE2, "MatchData", rb_cObject);
  re2_cScanner = rb_define_class_under(re2_mRE2, "Scanner", rb_cObject);
  re2_cSet = rb_define_class_under(re2_mRE2, "Set", rb_cObject);
  re2_eSetMatchError = rb_define_class_under(re2_cSet, "MatchError",
      rb_const_get(rb_cObject, rb_intern("StandardError")));
  re2_eSetUnsupportedError = rb_define_class_under(re2_cSet, "UnsupportedError",
      rb_const_get(rb_cObject, rb_intern("StandardError")));

  rb_define_alloc_func(re2_cRegexp,
      reinterpret_cast<VALUE (*)(VALUE)>(re2_regexp_allocate));
  rb_define_alloc_func(re2_cMatchData,
      reinterpret_cast<VALUE (*)(VALUE)>(re2_matchdata_allocate));
  rb_define_alloc_func(re2_cScanner,
      reinterpret_cast<VALUE (*)(VALUE)>(re2_scanner_allocate));
  rb_define_alloc_func(re2_cSet,
      reinterpret_cast<VALUE (*)(VALUE)>(re2_set_allocate));

  rb_define_method(re2_cMatchData, "string",
      re2_matchdata_string, 0);
  rb_define_method(re2_cMatchData, "regexp",
      re2_matchdata_regexp, 0);
  rb_define_method(re2_cMatchData, "to_a",
      re2_matchdata_to_a, 0);
  rb_define_method(re2_cMatchData, "size",
      re2_matchdata_size, 0);
  rb_define_method(re2_cMatchData, "length",
      re2_matchdata_size, 0);
  rb_define_method(re2_cMatchData, "begin",
      re2_matchdata_begin, 1);
  rb_define_method(re2_cMatchData, "end",
      re2_matchdata_end, 1);
  rb_define_method(re2_cMatchData, "pre_match",
      re2_matchdata_pre_match, 0);
  rb_define_method(re2_cMatchData, "post_match",
      re2_matchdata_post_match, 0);
  rb_define_method(re2_cMatchData, "offset",
      re2_matchdata_offset, 1);
  rb_define_method(re2_cMatchData, "bytebegin",
      re2_matchdata_bytebegin, 1);
  rb_define_method(re2_cMatchData, "byteend",
      re2_matchdata_byteend, 1);
  rb_define_method(re2_cMatchData, "byteoffset",
      re2_matchdata_byteoffset, 1);
  rb_define_method(re2_cMatchData, "match_length",
      re2_matchdata_match_length, 1);
  rb_define_method(re2_cMatchData, "[]", re2_matchdata_aref,
      -1);
  rb_define_method(re2_cMatchData, "to_s",
        re2_matchdata_to_s, 0);
  rb_define_method(re2_cMatchData, "inspect",
      re2_matchdata_inspect, 0);
  rb_define_method(re2_cMatchData, "deconstruct",
      re2_matchdata_deconstruct, 0);
  rb_define_method(re2_cMatchData, "captures",
      re2_matchdata_deconstruct, 0);
  rb_define_method(re2_cMatchData, "named_captures",
      re2_matchdata_named_captures, -1);
  rb_define_method(re2_cMatchData, "names",
      re2_matchdata_names, 0);
  rb_define_method(re2_cMatchData, "values_at",
      re2_matchdata_values_at, -1);
  rb_define_method(re2_cMatchData, "deconstruct_keys",
      re2_matchdata_deconstruct_keys, 1);
  rb_define_method(re2_cMatchData, "initialize_copy",
      re2_matchdata_initialize_copy, 1);

  rb_define_method(re2_cScanner, "string",
      re2_scanner_string, 0);
  rb_define_method(re2_cScanner, "eof?",
      re2_scanner_eof, 0);
  rb_define_method(re2_cScanner, "regexp",
      re2_scanner_regexp, 0);
  rb_define_method(re2_cScanner, "scan",
      re2_scanner_scan, 0);
  rb_define_method(re2_cScanner, "match",
      re2_scanner_match, 0);
  rb_define_method(re2_cScanner, "each_match",
      re2_scanner_each_match, 0);
  rb_define_method(re2_cScanner, "rewind",
      re2_scanner_rewind, 0);
  rb_define_method(re2_cScanner, "initialize_copy",
      re2_scanner_initialize_copy, 1);

  rb_define_singleton_method(re2_cRegexp, "match_has_endpos_argument?",
      re2_regexp_match_has_endpos_argument_p, 0);
  rb_define_method(re2_cRegexp, "initialize",
      re2_regexp_initialize, -1);
  rb_define_method(re2_cRegexp, "initialize_copy",
      re2_regexp_initialize_copy, 1);
  rb_define_method(re2_cRegexp, "ok?", re2_regexp_ok, 0);
  rb_define_method(re2_cRegexp, "error", re2_regexp_error,
      0);
  rb_define_method(re2_cRegexp, "error_arg",
      re2_regexp_error_arg, 0);
  rb_define_method(re2_cRegexp, "program_size",
      re2_regexp_program_size, 0);
  rb_define_method(re2_cRegexp, "options",
      re2_regexp_options, 0);
  rb_define_method(re2_cRegexp, "number_of_capturing_groups",
      re2_regexp_number_of_capturing_groups, 0);
  rb_define_method(re2_cRegexp, "named_capturing_groups",
      re2_regexp_named_capturing_groups, 0);
  rb_define_method(re2_cRegexp, "named_captures",
      re2_regexp_named_capturing_groups, 0);
  rb_define_method(re2_cRegexp, "names",
      re2_regexp_names, 0);
  rb_define_method(re2_cRegexp, "match", re2_regexp_match,
      -1);
  rb_define_method(re2_cRegexp, "match?",
      re2_regexp_match_p_with_options, -1);
  rb_define_method(re2_cRegexp, "partial_match?",
      re2_regexp_match_p, 1);
  rb_define_method(re2_cRegexp, "=~", re2_regexp_match_p, 1);
  rb_define_method(re2_cRegexp, "full_match?",
      re2_regexp_full_match_p, 1);
  rb_define_method(re2_cRegexp, "scan",
      re2_regexp_scan, 1);
  rb_define_method(re2_cRegexp, "to_s", re2_regexp_to_s, 0);
  rb_define_method(re2_cRegexp, "pattern", re2_regexp_to_s,
      0);
  rb_define_method(re2_cRegexp, "source", re2_regexp_to_s,
      0);
  rb_define_method(re2_cRegexp, "inspect",
      re2_regexp_inspect, 0);
  rb_define_method(re2_cRegexp, "utf8?", re2_regexp_utf8,
      0);
  rb_define_method(re2_cRegexp, "posix_syntax?",
      re2_regexp_posix_syntax, 0);
  rb_define_method(re2_cRegexp, "longest_match?",
      re2_regexp_longest_match, 0);
  rb_define_method(re2_cRegexp, "log_errors?",
      re2_regexp_log_errors, 0);
  rb_define_method(re2_cRegexp, "max_mem",
      re2_regexp_max_mem, 0);
  rb_define_method(re2_cRegexp, "literal?",
      re2_regexp_literal, 0);
  rb_define_method(re2_cRegexp, "never_nl?",
      re2_regexp_never_nl, 0);
  rb_define_method(re2_cRegexp, "case_sensitive?",
      re2_regexp_case_sensitive, 0);
  rb_define_method(re2_cRegexp, "case_insensitive?",
      re2_regexp_case_insensitive, 0);
  rb_define_method(re2_cRegexp, "casefold?",
      re2_regexp_case_insensitive, 0);
  rb_define_method(re2_cRegexp, "perl_classes?",
      re2_regexp_perl_classes, 0);
  rb_define_method(re2_cRegexp, "word_boundary?",
      re2_regexp_word_boundary, 0);
  rb_define_method(re2_cRegexp, "one_line?",
      re2_regexp_one_line, 0);

  rb_define_singleton_method(re2_cSet, "match_raises_errors?",
      re2_set_match_raises_errors_p, 0);
  rb_define_singleton_method(re2_cSet, "size?",
      re2_set_size_p, 0);
  rb_define_method(re2_cSet, "initialize",
      re2_set_initialize, -1);
  rb_define_method(re2_cSet, "initialize_copy",
      re2_set_initialize_copy, 1);
  rb_define_method(re2_cSet, "add", re2_set_add, 1);
  rb_define_method(re2_cSet, "compile", re2_set_compile, 0);
  rb_define_method(re2_cSet, "match", re2_set_match, -1);
  rb_define_method(re2_cSet, "size", re2_set_size, 0);
  rb_define_method(re2_cSet, "length", re2_set_size, 0);

  rb_define_module_function(re2_mRE2, "replace",
      re2_replace, 3);
  rb_define_module_function(re2_mRE2, "Replace",
      re2_replace, 3);
  rb_define_module_function(re2_mRE2, "global_replace",
      re2_global_replace, 3);
  rb_define_module_function(re2_mRE2, "GlobalReplace",
      re2_global_replace, 3);
  rb_define_module_function(re2_mRE2, "extract",
      re2_extract, 3);
  rb_define_module_function(re2_mRE2, "QuoteMeta",
      re2_escape, 1);
  rb_define_module_function(re2_mRE2, "escape",
      re2_escape, 1);
  rb_define_module_function(re2_mRE2, "quote",
      re2_escape, 1);
  rb_define_singleton_method(re2_cRegexp, "escape",
      re2_escape, 1);
  rb_define_singleton_method(re2_cRegexp, "quote",
      re2_escape, 1);

  // (see RE2::Regexp#initialize)
  rb_define_singleton_method(re2_cRegexp, "compile",
      rb_class_new_instance, -1);

  rb_define_module_function(rb_mKernel, "RE2", re2_re2, -1);

  /* Create the symbols used in options. */
  id_utf8 = rb_intern("utf8");
  id_posix_syntax = rb_intern("posix_syntax");
  id_longest_match = rb_intern("longest_match");
  id_log_errors = rb_intern("log_errors");
  id_max_mem = rb_intern("max_mem");
  id_literal = rb_intern("literal");
  id_never_nl = rb_intern("never_nl");
  id_case_sensitive = rb_intern("case_sensitive");
  id_perl_classes = rb_intern("perl_classes");
  id_word_boundary = rb_intern("word_boundary");
  id_one_line = rb_intern("one_line");
  id_unanchored = rb_intern("unanchored");
  id_anchor = rb_intern("anchor");
  id_anchor_start = rb_intern("anchor_start");
  id_anchor_both = rb_intern("anchor_both");
  id_exception = rb_intern("exception");
  id_submatches = rb_intern("submatches");
  id_startpos = rb_intern("startpos");
  id_endpos = rb_intern("endpos");
  id_symbolize_names = rb_intern("symbolize_names");
}
