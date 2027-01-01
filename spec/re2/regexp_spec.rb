# frozen_string_literal: true

require "rbconfig/sizeof"

RSpec.describe RE2::Regexp do
  INT_MAX = 2**(RbConfig::SIZEOF.fetch("int") * 8 - 1) - 1

  describe "#initialize" do
    it "returns an instance given only a pattern" do
      re = RE2::Regexp.new('woo')

      expect(re).to be_a(RE2::Regexp)
    end

    it "returns an instance given a pattern and options" do
      re = RE2::Regexp.new('woo', case_sensitive: false)

      expect(re).to be_a(RE2::Regexp)
    end

    it "accepts patterns containing null bytes" do
      re = RE2::Regexp.new("a\0b")

      expect(re.pattern).to eq("a\0b")
    end

    it "raises an error if given an inappropriate type" do
      expect { RE2::Regexp.new(nil) }.to raise_error(TypeError)
    end

    it "allows invalid patterns to be created" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re).to be_a(RE2::Regexp)
    end

    it "supports passing something that can be coerced to a String as input" do
      re = RE2::Regexp.new(StringLike.new('w(o)(o)'))

      expect(re).to be_a(RE2::Regexp)
    end

    it "returns a frozen object" do
      expect(RE2::Regexp.new('woo')).to be_frozen
    end

    it "cannot be re-initialized" do
      re = RE2::Regexp.new('woo')

      expect { re.send(:initialize, 'bar') }.to raise_error(FrozenError)
    end

    it "cannot be re-initialized while parsing options" do
      re = described_class.allocate
      options = Hash.new { |_, key| re.send(:initialize, 'bar') if key == :utf8 }

      expect { re.send(:initialize, 'woo', options) }.to raise_error(FrozenError)
    end
  end

  describe "#dup" do
    it "returns a copy with the same pattern" do
      re = described_class.new('(\d+)')
      copy = re.dup

      expect(copy.to_s).to eq('(\d+)')
    end

    it "returns a different object" do
      re = described_class.new('(\d+)')
      copy = re.dup

      expect(copy).to_not equal(re)
    end

    it "returns a valid copy" do
      re = described_class.new('(\d+)')
      copy = re.dup

      expect(copy.ok?).to eq(true)
    end

    it "copies options from the original" do
      re = described_class.new('(\d+)', case_sensitive: false)
      copy = re.dup

      expect(copy).to_not be_case_sensitive
    end

    it "returns a frozen copy" do
      re = described_class.new('(\d+)')
      copy = re.dup

      expect(copy).to be_frozen
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.dup }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#clone" do
    it "returns a copy with the same pattern" do
      re = described_class.new('woo')
      copy = re.clone

      expect(copy.to_s).to eq('woo')
    end

    it "returns a frozen copy" do
      re = described_class.new('woo')
      copy = re.clone

      expect(copy).to be_frozen
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.clone }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe ".compile" do
    it "returns an instance given only a pattern" do
      re = RE2::Regexp.compile('woo')

      expect(re).to be_a(RE2::Regexp)
    end

    it "returns an instance given a pattern and options" do
      re = RE2::Regexp.compile('woo', case_sensitive: false)
      expect(re).to be_a(RE2::Regexp)
    end

    it "accepts patterns containing null bytes" do
      re = RE2::Regexp.compile("a\0b")

      expect(re.pattern).to eq("a\0b")
    end

    it "raises an error if given an inappropriate type" do
      expect { RE2::Regexp.compile(nil) }.to raise_error(TypeError)
    end

    it "allows invalid patterns to be created" do
      re = RE2::Regexp.compile('???', log_errors: false)

      expect(re).to be_a(RE2::Regexp)
    end

    it "supports passing something that can be coerced to a String as input" do
      re = RE2::Regexp.compile(StringLike.new('w(o)(o)'))

      expect(re).to be_a(RE2::Regexp)
    end
  end

  describe "#options" do
    it "returns a hash of options" do
      options = RE2::Regexp.new('woo').options
      expect(options).to be_a(Hash)
    end

    it "is populated with default options when nothing has been set" do
      expect(RE2::Regexp.new('woo').options).to include(
        utf8: true,
        posix_syntax: false,
        longest_match: false,
        log_errors: true,
        literal: false,
        never_nl: false,
        case_sensitive: true,
        perl_classes: false,
        word_boundary: false,
        one_line: false
      )
    end

    it "is populated with overridden options when specified" do
      options = RE2::Regexp.new('woo', case_sensitive: false).options

      expect(options).to include(case_sensitive: false)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.options }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#error" do
    it "returns nil if there is no error" do
      error = RE2::Regexp.new('woo').error

      expect(error).to be_nil
    end

    # Use log_errors: false to suppress RE2's logging to STDERR.
    it "contains the error string if there is an error" do
      error = RE2::Regexp.new('wo(o', log_errors: false).error

      expect(error).to eq("missing ): wo(o")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.error }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#error_arg" do
    it "returns nil if there is no error" do
      error_arg = RE2::Regexp.new('woo').error_arg

      expect(error_arg).to be_nil
    end

    it "returns the offending portion of the pattern if there is an error" do
      error_arg = RE2::Regexp.new('wo(o', log_errors: false).error_arg

      expect(error_arg).to eq("wo(o")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.error_arg }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#program_size" do
    it "returns a numeric value" do
      program_size = RE2::Regexp.new('w(o)(o)').program_size

      expect(program_size).to be_an(Integer)
    end

    it "returns -1 for an invalid pattern" do
      program_size = RE2::Regexp.new('???', log_errors: false).program_size

      expect(program_size).to eq(-1)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.program_size }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#pattern" do
    it "returns the original pattern" do
      pattern = RE2::Regexp.new('w(o)(o)').pattern

      expect(pattern).to eq("w(o)(o)")
    end

    it "returns the pattern even if invalid" do
      pattern = RE2::Regexp.new('???', log_errors: false).pattern

      expect(pattern).to eq("???")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.pattern }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#inspect" do
    it "shows the class name and original pattern" do
      string = RE2::Regexp.new('w(o)(o)').inspect

      expect(string).to eq("#<RE2::Regexp /w(o)(o)/>")
    end

    it "respects the pattern's original encoding" do
      string = RE2::Regexp.new('w(o)(o)', utf8: false).inspect

      expect(string.encoding).to eq(Encoding::ISO_8859_1)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.inspect }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#utf8?" do
    it "returns true by default" do
      expect(RE2::Regexp.new('woo')).to be_utf8
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', utf8: false)

      expect(re).to_not be_utf8
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.utf8? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#posix_syntax?" do
    it "returns false by default" do
      expect(RE2::Regexp.new('woo')).to_not be_posix_syntax
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', posix_syntax: true)

      expect(re).to be_posix_syntax
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.posix_syntax? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#literal?" do
    it "returns false by default" do
      expect(RE2::Regexp.new('woo')).to_not be_literal
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', literal: true)

      expect(re).to be_literal
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.literal? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#never_nl?" do
    it "returns false by default" do
      expect(RE2::Regexp.new('woo')).to_not be_never_nl
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', never_nl: true)

      expect(re).to be_never_nl
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.never_nl? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#case_sensitive?" do
    it "returns true by default" do
      expect(RE2::Regexp.new('woo')).to be_case_sensitive
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', case_sensitive: false)
      expect(re).to_not be_case_sensitive
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.case_sensitive? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#case_insensitive?" do
    it "returns false by default" do
      expect(RE2::Regexp.new('woo')).to_not be_case_insensitive
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', case_sensitive: false)

      expect(re).to be_case_insensitive
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.case_insensitive? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#casefold?" do
    it "returns true by default" do
      expect(RE2::Regexp.new('woo')).to_not be_casefold
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', case_sensitive: false)

      expect(re).to be_casefold
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.casefold? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#longest_match?" do
    it "returns false by default" do
      expect(RE2::Regexp.new('woo')).to_not be_casefold
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', longest_match: true)

      expect(re).to be_longest_match
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.longest_match? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#log_errors?" do
    it "returns true by default" do
      expect(RE2::Regexp.new('woo')).to be_log_errors
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', log_errors: false)

      expect(re).to_not be_log_errors
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.log_errors? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#perl_classes?" do
    it "returns false by default" do
      expect(RE2::Regexp.new('woo')).to_not be_perl_classes
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', perl_classes: true)

      expect(re).to be_perl_classes
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.perl_classes? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#word_boundary?" do
    it "returns false by default" do
      expect(RE2::Regexp.new('woo')).to_not be_word_boundary
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', word_boundary: true)

      expect(re).to be_word_boundary
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.word_boundary? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#one_line?" do
    it "returns false by default" do
      expect(RE2::Regexp.new('woo')).to_not be_one_line
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', one_line: true)

      expect(re).to be_one_line
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.one_line? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#max_mem" do
    it "returns the default max memory" do
      expect(RE2::Regexp.new('woo').max_mem).to eq(8388608)
    end

    it "can be overridden on initialization" do
      re = RE2::Regexp.new('woo', max_mem: 1024)

      expect(re.max_mem).to eq(1024)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.max_mem }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#match" do
    it "returns match data given only text if the pattern has capturing groups" do
      re = RE2::Regexp.new('My name is (\w+) (\w+)')

      expect(re.match("My name is Alice Bloggs")).to be_a(RE2::MatchData)
    end

    it "returns only the whole match given only text if the pattern has no capturing groups" do
      re = RE2::Regexp.new('My name is \w+ \w+')

      expect(re.match("My name is Alice Bloggs").to_a).to eq(["My name is Alice Bloggs"])
    end

    it "returns nil if the text does not match a pattern with no capturing groups" do
      re = RE2::Regexp.new('My name is \w+ \w+')

      expect(re.match("My age is 99")).to be_nil
    end

    it "returns nil for nil" do
      re = RE2::Regexp.new('.*')

      expect(re.match(nil)).to be_nil
    end

    it "matches against symbols" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match(:abc123)).to be_a(RE2::MatchData)
    end

    it "supports matching against text containing null bytes" do
      re = RE2::Regexp.new("a\0b")

      expect(re.match("a\0b").to_a).to eq(["a\0b"])
    end

    it "returns nil if the text does not match the pattern" do
      re = RE2::Regexp.new('My name is (\w+) (\w+)')

      expect(re.match("My age is 99")).to be_nil
    end

    it "accepts text that can be coerced to a string" do
      re = RE2::Regexp.new('My name is (\w+) (\w+)')

      expect(re.match(StringLike.new("My name is Alice Bloggs"))).to be_a(RE2::MatchData)
    end

    it "raises an exception when given text that cannot be coerced to a string" do
      re = RE2::Regexp.new('My name is (\w+) (\w+)')

      expect { re.match(0) }.to raise_error(TypeError)
    end

    it "returns nil with an invalid pattern" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re.match("My name is Alice Bloggs")).to be_nil
    end

    it "returns nil with an invalid pattern and options" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re.match('foo bar', startpos: 1)).to be_nil
    end

    it "returns nil with an invalid pattern and no submatches" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re.match('foo bar', submatches: 0)).to be_nil
    end

    it "accepts an offset at which to start matching", :aggregate_failures do
      re = RE2::Regexp.new('(\w+) (\w+)')
      md = re.match("one two three", startpos: 4)

      expect(md[1]).to eq("two")
      expect(md[2]).to eq("three")
    end

    it "returns nil if using a starting offset past the end of the text" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('(\w+) (\w+)', log_errors: false)

      expect(re.match("one two three", startpos: 20, endpos: 21)).to be_nil
    end

    it "raises an exception when given a negative starting offset" do
      re = RE2::Regexp.new('(\w+) (\w+)')

      expect { re.match("one two three", startpos: -1) }.to raise_error(ArgumentError, "startpos should be >= 0")
    end

    it "raises an exception when given a starting offset past the default ending offset" do
      re = RE2::Regexp.new('(\w+) (\w+)')

      expect { re.match("one two three", startpos: 30) }.to raise_error(ArgumentError, "startpos should be <= endpos")
    end

    it "accepts an offset at which to end matching", :aggregate_failures do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('(\w+) (\w+)')
      md = re.match("one two three", endpos: 6)

      expect(md[1]).to eq("one")
      expect(md[2]).to eq("tw")
    end

    it "returns nil if using a ending offset at the start of the text" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('(\w+) (\w+)')

      expect(re.match("one two three", endpos: 0)).to be_nil
    end

    it "raises an exception when given a negative ending offset" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('(\w+) (\w+)')

      expect { re.match("one two three", endpos: -1) }.to raise_error(ArgumentError, "endpos should be >= 0")
    end

    it "raises an exception when given an ending offset before the starting offset" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('(\w+) (\w+)')

      expect { re.match("one two three", startpos: 3, endpos: 0) }.to raise_error(ArgumentError, "startpos should be <= endpos")
    end

    it "raises an error if given an ending offset and RE2 does not support it" do
      skip "Underlying RE2::Match has endpos argument" if RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('(\w+) (\w+)')

      expect { re.match("one two three", endpos: 3) }.to raise_error(RE2::Regexp::UnsupportedError)
    end

    it "does not truncate startpos to 32 bits" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?
      skip "size_t is not larger than a 32-bit int" if RbConfig::SIZEOF.fetch("size_t") <= (32 / 8)

      re = RE2::Regexp.new('(\w+)', log_errors: false)

      expect(re.match("one two three", startpos: 2_147_483_648, endpos: 2_147_483_649)).to be_nil
    end

    it "does not truncate endpos to 32 bits" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?
      skip "size_t is not larger than a 32-bit int" if RbConfig::SIZEOF.fetch("size_t") <= (32 / 8)

      re = RE2::Regexp.new('(\w+)', log_errors: false)

      expect(re.match("one two three", endpos: 2_147_483_648)).to be_nil
    end

    it "does not anchor matches by default when extracting submatches" do
      re = RE2::Regexp.new('(two)')

      expect(re.match("one two three")).to be_a(RE2::MatchData)
    end

    it "returns only the whole match given zero submatches with the legacy syntax" do
      re = RE2::Regexp.new('(two)')

      expect(re.match("one two three", 0).to_a).to eq(["two"])
    end

    it "does not anchor matches by default without extracting submatches" do
      re = RE2::Regexp.new('(two)')

      expect(re.match("one two three", submatches: 0).to_a).to eq(["two"])
    end

    it "can explicitly match without anchoring when extracting submatches" do
      re = RE2::Regexp.new('(two)')

      expect(re.match("one two three", anchor: :unanchored)).to be_a(RE2::MatchData)
    end

    it "can explicitly match with neither anchoring nor extracting submatches" do
      re = RE2::Regexp.new('(two)')

      expect(re.match("one two three", anchor: :unanchored, submatches: 0).to_a).to eq(["two"])
    end

    it "can anchor matches at the start when extracting submatches", :aggregate_failures do
      re = RE2::Regexp.new('(two)')

      expect(re.match("two three", anchor: :anchor_start)).to be_a(RE2::MatchData)
      expect(re.match("one two three", anchor: :anchor_start)).to be_nil
    end

    it "can anchor matches at the start without extracting submatches", :aggregate_failures do
      re = RE2::Regexp.new('(two)')

      expect(re.match("two three", anchor: :anchor_start, submatches: 0).to_a).to eq(["two"])
      expect(re.match("one two three", anchor: :anchor_start, submatches: 0)).to be_nil
    end

    it "can anchor matches at both ends when extracting submatches", :aggregate_failures do
      re = RE2::Regexp.new('(two)')

      expect(re.match("two three", anchor: :anchor_both)).to be_nil
      expect(re.match("two", anchor: :anchor_both)).to be_a(RE2::MatchData)
    end

    it "does not anchor matches when given a nil anchor" do
      re = RE2::Regexp.new('(two)')

      expect(re.match("one two three", anchor: nil)).to be_a(RE2::MatchData)
    end

    it "raises an exception when given an invalid anchor" do
      re = RE2::Regexp.new('(two)')

      expect { re.match("one two three", anchor: :invalid) }.to raise_error(ArgumentError, "anchor should be one of: :unanchored, :anchor_start, :anchor_both")
    end

    it "raises an exception when given a non-symbol anchor" do
      re = RE2::Regexp.new('(two)')

      expect { re.match("one two three", anchor: 0) }.to raise_error(TypeError)
    end

    it "extracts all submatches by default", :aggregate_failures do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')
      md = re.match("one two three")

      expect(md[1]).to eq("one")
      expect(md[2]).to eq("two")
      expect(md[3]).to eq("three")
    end

    it "supports extracting submatches containing null bytes" do
      re = RE2::Regexp.new("(a\0b)")
      md = re.match("a\0bc")

      expect(md[1]).to eq("a\0b")
    end

    it "extracts a specific number of submatches", :aggregate_failures do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')
      md = re.match("one two three", submatches: 2)

      expect(md[1]).to eq("one")
      expect(md[2]).to eq("two")
      expect(md[3]).to be_nil
    end

    it "pads submatches with nil when requesting more than the number of capturing groups" do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')
      md = re.match("one two three", submatches: 5)

      expect(md.to_a).to eq(["one two three", "one", "two", "three", nil, nil])
    end

    it "raises an exception when given a negative number of submatches" do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')

      expect { re.match("one two three", submatches: -1) }.to raise_error(ArgumentError, "number of matches should be >= 0")
    end

    it "raises an exception when given a non-numeric number of submatches" do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')

      expect { re.match("one two three", submatches: :invalid) }.to raise_error(TypeError)
    end

    it "raises an exception when given too large a number of submatches" do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')

      expect { re.match("one two three", submatches: INT_MAX) }.to raise_error(RangeError, "number of matches should be < #{INT_MAX}")
    end

    it "defaults to extracting all submatches when given nil", :aggregate_failures do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')
      md = re.match("one two three", submatches: nil)

      expect(md[1]).to eq("one")
      expect(md[2]).to eq("two")
      expect(md[3]).to eq("three")
    end

    it "accepts passing the number of submatches instead of options for backward compatibility", :aggregate_failures do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')
      md = re.match("one two three", 2)

      expect(md[1]).to eq("one")
      expect(md[2]).to eq("two")
      expect(md[3]).to be_nil
    end

    it "raises an exception if given too large a number of submatches instead of options" do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')

      expect { re.match("one two three", INT_MAX) }.to raise_error(RangeError, "number of matches should be < #{INT_MAX}")
    end

    it "raises an exception when given invalid options" do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')

      expect { re.match("one two three", :invalid) }.to raise_error(TypeError)
    end

    it "accepts anything that can be coerced to a hash as options", :aggregate_failures do
      re = RE2::Regexp.new('(\w+) (\w+) (\w+)')

      expect(re.match("one two three", nil)).to be_a(RE2::MatchData)
    end

    it "raises an error when startpos exceeds INT_MAX on old RE2 ABI" do
      skip "Underlying RE2::Match does not take int startpos" if RE2::Regexp.match_has_endpos_argument?
      skip "size_t is not larger than a 32-bit int" if RbConfig::SIZEOF.fetch("size_t") <= (32 / 8)

      re = RE2::Regexp.new('(\w+)', log_errors: false)

      expect { re.match("test", start_pos: 2_147_483_648) }.to raise_error(RangeError, /startpos should be <=/)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.match("test") }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end

    it "can be run concurrently" do
      re = RE2::Regexp.new('(\w+)\s(\w+)')

      threads = 10.times.map do
        Thread.new { re.match("one two").values_at(1, 2) }
      end

      expect(threads.map(&:value)).to all(eq(["one", "two"]))
    end

    it "can be run concurrently with text long enough to release the GVL" do
      re = RE2::Regexp.new('(\w+)\s(\w+)')
      text = "one two" + "!" * 4096

      threads = 10.times.map do
        Thread.new { re.match(text).values_at(1, 2) }
      end

      expect(threads.map(&:value)).to all(eq(["one", "two"]))
    end

    it "supports patterns with many capturing groups" do
      re = RE2::Regexp.new("(a)" * 200)

      expect(re.match("a" * 200).to_a).to eq(["a" * 200] + ["a"] * 200)
    end

    it "raises a timeout that interrupts it" do
      re = RE2::Regexp.new('(b)')
      text = "a" * 1_000_000

      expect { Timeout.timeout(0.001) { loop { re.match(text) } } }.to raise_error(Timeout::Error)
    end
  end

  describe "#match?" do
    it "returns only true or false even if there are capturing groups", :aggregate_failures do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect(re.match?("My name is Alice Bloggs")).to eq(true)
      expect(re.match?("My age is 99")).to eq(false)
    end

    it "returns false if the pattern is invalid" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re.match?("My name is Alice Bloggs")).to eq(false)
    end

    it "returns false for nil" do
      re = RE2::Regexp.new('.*')

      expect(re.match?(nil)).to eq(false)
    end

    it "matches against symbols" do
      re = RE2::Regexp.new('\d+')

      expect(re.match?(:abc123)).to eq(true)
    end

    it "raises an exception if text cannot be coerced to a string" do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect { re.match?(0) }.to raise_error(TypeError)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.match?("test") }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end

    it "can be run concurrently" do
      re = RE2::Regexp.new('(\w+)\s(\w+)')

      threads = 10.times.map do
        Thread.new { re.match?("one two") }
      end

      expect(threads.map(&:value)).to all(eq(true))
    end

    it "can be run concurrently with text long enough to release the GVL" do
      re = RE2::Regexp.new('(\w+)\s(\w+)')
      text = "!" * 4096 + "one two"

      threads = 10.times.map do
        Thread.new { re.match?(text) }
      end

      expect(threads.map(&:value)).to all(eq(true))
    end

    it "only matches from the given startpos" do
      re = RE2::Regexp.new('\d+')

      expect(re.match?("123 abc", startpos: 3)).to eq(false)
    end

    it "only matches up to the given endpos" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('\d+')

      expect(re.match?("abc 123", endpos: 3)).to eq(false)
    end

    it "matches between the given startpos and endpos" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('\d+')

      expect(re.match?("abc 123 def", startpos: 3, endpos: 7)).to eq(true)
    end

    it "only matches at the start of the text if anchored at the start" do
      re = RE2::Regexp.new('\d+')

      expect(re.match?("abc 123", anchor: :anchor_start)).to eq(false)
    end

    it "only matches the text from startpos to endpos if anchored at both ends" do
      re = RE2::Regexp.new('\d+')

      expect(re.match?("abc 123", startpos: 4, anchor: :anchor_both)).to eq(true)
    end

    it "returns true or false even if given a number of submatches" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match?("abc 123", submatches: 1)).to eq(true)
    end

    it "returns false if given nil and options" do
      re = RE2::Regexp.new('\d+')

      expect(re.match?(nil, startpos: 1)).to eq(false)
    end

    it "returns false if the pattern is invalid and options are given" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re.match?("abc", startpos: 1)).to eq(false)
    end

    it "raises an argument error if given an invalid anchor" do
      re = RE2::Regexp.new('\d+')

      expect { re.match?("abc 123", anchor: :middle) }.to raise_error(ArgumentError)
    end

    it "raises an argument error if given a negative startpos" do
      re = RE2::Regexp.new('\d+')

      expect { re.match?("abc 123", startpos: -1) }.to raise_error(ArgumentError)
    end

    it "raises an argument error if given a startpos after the endpos" do
      skip "Underlying RE2::Match does not have endpos argument" unless RE2::Regexp.match_has_endpos_argument?

      re = RE2::Regexp.new('\d+')

      expect { re.match?("abc 123", startpos: 5, endpos: 2) }.to raise_error(ArgumentError)
    end

    it "raises a type error if given options that cannot be coerced to a hash" do
      re = RE2::Regexp.new('\d+')

      expect { re.match?("abc 123", 1) }.to raise_error(TypeError)
    end
  end

  describe "#partial_match?" do
    it "returns only true or false even if there are capturing groups", :aggregate_failures do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect(re.partial_match?("My name is Alice Bloggs")).to eq(true)
      expect(re.partial_match?("My age is 99")).to eq(false)
    end

    it "supports matching against text containing null bytes", :aggregate_failures do
      re = RE2::Regexp.new("a\0b")

      expect(re.partial_match?("a\0b")).to eq(true)
      expect(re.partial_match?("ab")).to eq(false)
    end

    it "returns false if the pattern is invalid" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re.partial_match?("My name is Alice Bloggs")).to eq(false)
    end

    it "returns false for nil" do
      re = RE2::Regexp.new('.*')

      expect(re.partial_match?(nil)).to eq(false)
    end

    it "matches against symbols" do
      re = RE2::Regexp.new('\d+')

      expect(re.partial_match?(:abc123)).to eq(true)
    end

    it "raises an exception if text cannot be coerced to a string" do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect { re.partial_match?(0) }.to raise_error(TypeError)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.partial_match?("test") }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end

    it "can be run concurrently" do
      re = RE2::Regexp.new('(\d+)')

      threads = 10.times.map do
        Thread.new { re.partial_match?("alice 123") }
      end

      expect(threads.map(&:value)).to all(eq(true))
    end
  end

  describe "#=~" do
    it "returns only true or false even if there are capturing groups", :aggregate_failures do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect(re =~ "My name is Alice Bloggs").to eq(true)
      expect(re =~ "My age is 99").to eq(false)
    end

    it "supports matching against text containing null bytes", :aggregate_failures do
      re = RE2::Regexp.new("a\0b")

      expect(re =~ "a\0b").to eq(true)
      expect(re =~ "ab").to eq(false)
    end

    it "returns false if the pattern is invalid" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re =~ "My name is Alice Bloggs").to eq(false)
    end

    it "returns false for nil" do
      re = RE2::Regexp.new('.*')

      expect(re =~ nil).to eq(false)
    end

    it "matches against symbols" do
      re = RE2::Regexp.new('\d+')

      expect(re =~ :abc123).to eq(true)
    end

    it "raises an exception if text cannot be coerced to a string" do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect { re =~ 0 }.to raise_error(TypeError)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate =~ "test" }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#==" do
    it "returns true for regexps with the same pattern and options" do
      expect(RE2::Regexp.new('a(b)', case_sensitive: false)).to eq(RE2::Regexp.new('a(b)', case_sensitive: false))
    end

    it "returns false for regexps with different patterns" do
      expect(RE2::Regexp.new('a(b)')).not_to eq(RE2::Regexp.new('a(c)'))
    end

    it "returns false for regexps with different options" do
      expect(RE2::Regexp.new('a(b)')).not_to eq(RE2::Regexp.new('a(b)', case_sensitive: false))
    end

    it "returns false for a String with the same pattern" do
      expect(RE2::Regexp.new('a(b)')).not_to eq('a(b)')
    end

    it "is aliased to eql?" do
      expect(RE2::Regexp.new('a(b)')).to eql(RE2::Regexp.new('a(b)'))
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate == RE2::Regexp.new('a') }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#hash" do
    it "is the same for equal regexps" do
      expect(RE2::Regexp.new('a(b)').hash).to eq(RE2::Regexp.new('a(b)').hash)
    end

    it "differs for regexps with different options" do
      expect(RE2::Regexp.new('a(b)').hash).not_to eq(RE2::Regexp.new('a(b)', case_sensitive: false).hash)
    end

    it "allows regexps to be used as Hash keys" do
      hash = { RE2::Regexp.new('a(b)') => :found }

      expect(hash[RE2::Regexp.new('a(b)')]).to eq(:found)
    end

    it "allows regexps to be deduplicated" do
      expect([RE2::Regexp.new('a'), RE2::Regexp.new('a')].uniq.size).to eq(1)
    end
  end

  describe "#===" do
    it "returns only true or false even if there are capturing groups", :aggregate_failures do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect(re === "My name is Alice Bloggs").to eq(true)
      expect(re === "My age is 99").to eq(false)
    end

    it "returns false if the pattern is invalid" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re === "My name is Alice Bloggs").to eq(false)
    end

    it "matches against symbols" do
      re = RE2::Regexp.new('\d+')

      expect(re === :abc123).to eq(true)
    end

    it "returns false if text cannot be coerced to a string" do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect(re === 0).to eq(false)
    end

    it "returns false for nil" do
      re = RE2::Regexp.new('.*')

      expect(re === nil).to eq(false)
    end

    it "can be used in a case statement" do
      result = case 123
               when RE2::Regexp.new('\d+') then :matched
               else :not_matched
               end

      expect(result).to eq(:not_matched)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate === "test" }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#full_match?" do
    it "returns only true or false even if there are capturing groups", :aggregate_failures do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect(re.full_match?("My name is Alice Bloggs")).to eq(true)
      expect(re.full_match?("My name is Alice Bloggs and I am 99")).to eq(false)
    end

    it "supports matching against text containing null bytes", :aggregate_failures do
      re = RE2::Regexp.new("a\0b")

      expect(re.full_match?("a\0b")).to eq(true)
      expect(re.full_match?("a\0bc")).to eq(false)
    end

    it "returns false if the pattern is invalid" do
      re = RE2::Regexp.new('???', log_errors: false)

      expect(re.full_match?("My name is Alice Bloggs")).to eq(false)
    end

    it "returns false for nil" do
      re = RE2::Regexp.new('.*')

      expect(re.full_match?(nil)).to eq(false)
    end

    it "matches against symbols" do
      re = RE2::Regexp.new('\w+')

      expect(re.full_match?(:abc123)).to eq(true)
    end

    it "raises an exception if text cannot be coerced to a string" do
      re = RE2::Regexp.new('My name is (\S+) (\S+)')

      expect { re.full_match?(0) }.to raise_error(TypeError)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.full_match?("test") }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end

    it "can be run concurrently" do
      re = RE2::Regexp.new('(\w+) (\d+)')

      threads = 10.times.map do
        Thread.new { re.full_match?("alice 123") }
      end

      expect(threads.map(&:value)).to all(eq(true))
    end

    it "can be run concurrently with text long enough to release the GVL" do
      re = RE2::Regexp.new('(\w+) (\d+)')
      text = "a" * 4096 + " 123"

      threads = 10.times.map do
        Thread.new { re.full_match?(text) }
      end

      expect(threads.map(&:value)).to all(eq(true))
    end
  end

  describe "#ok?" do
    it "returns true for valid patterns", :aggregate_failures do
      expect(RE2::Regexp.new('woo')).to be_ok
      expect(RE2::Regexp.new('wo(o)')).to be_ok
      expect(RE2::Regexp.new('((\d)\w+){3,}')).to be_ok
    end

    it "returns false for invalid patterns", :aggregate_failures do
      expect(RE2::Regexp.new('wo(o', log_errors: false)).to_not be_ok
      expect(RE2::Regexp.new('wo[o', log_errors: false)).to_not be_ok
      expect(RE2::Regexp.new('*', log_errors: false)).to_not be_ok
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.ok? }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe ".escape" do
    it "transforms a string into a regexp" do
      expect(RE2::Regexp.escape("1.5-2.0?")).to eq('1\.5\-2\.0\?')
    end
  end

  describe ".quote" do
    it "transforms a string into a regexp" do
      expect(RE2::Regexp.quote("1.5-2.0?")).to eq('1\.5\-2\.0\?')
    end
  end

  describe "#number_of_capturing_groups" do
    it "returns the number of groups in a pattern", :aggregate_failures do
      expect(RE2::Regexp.new('(a)(b)(c)').number_of_capturing_groups).to eq(3)
      expect(RE2::Regexp.new('abc').number_of_capturing_groups).to eq(0)
      expect(RE2::Regexp.new('a((b)c)').number_of_capturing_groups).to eq(2)
    end

    it "returns -1 for an invalid pattern" do
      expect(RE2::Regexp.new('???', log_errors: false).number_of_capturing_groups).to eq(-1)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.number_of_capturing_groups }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#named_capturing_groups" do
    it "returns a hash of names to indices" do
      expect(RE2::Regexp.new('(?P<bob>a)').named_capturing_groups).to be_a(Hash)
    end

    it "maps names to indices with only one group" do
      groups = RE2::Regexp.new('(?P<bob>a)').named_capturing_groups

      expect(groups).to eq("bob" => 1)
    end

    it "maps names to indices with several groups" do
      groups = RE2::Regexp.new('(?P<bob>a)(o)(?P<rob>e)').named_capturing_groups

      expect(groups).to eq("bob" => 1, "rob" => 3)
    end

    it "returns an empty hash for an invalid regexp" do
      expect(RE2::Regexp.new('???', log_errors: false).named_capturing_groups).to be_empty
    end

    it "returns names as UTF-8 even if the pattern is Latin-1" do
      groups = RE2::Regexp.new('(?P<bob>a)', utf8: false).named_capturing_groups
      key = groups.keys.first

      expect(key.encoding).to eq(Encoding::UTF_8)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.named_capturing_groups }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#names" do
    it "returns an array of names of named capturing groups" do
      expect(RE2::Regexp.new('(?P<bob>a)(?P<rob>b)').names).to eq(["bob", "rob"])
    end

    it "returns an empty array if there are no named capturing groups" do
      expect(RE2::Regexp.new('(a)(b)').names).to be_empty
    end

    it "returns an empty array for a pattern with no capturing groups" do
      expect(RE2::Regexp.new('ab').names).to be_empty
    end

    it "returns an empty array for an invalid regexp" do
      expect(RE2::Regexp.new('???', log_errors: false).names).to be_empty
    end

    it "returns UTF-8 strings if the pattern is UTF-8" do
      re = RE2::Regexp.new('(?P<café>\d+)', log_errors: false)
      skip "Underlying RE2 does not support non-ASCII capturing group names" unless re.ok?

      expect(re.names.first.encoding).to eq(Encoding::UTF_8)
    end

    it "returns UTF-8 strings if the pattern is not UTF-8" do
      re = RE2::Regexp.new('(?P<café>a)'.encode("ISO-8859-1"), utf8: false, log_errors: false)
      skip "Underlying RE2 does not support non-ASCII capturing group names" unless re.ok?

      expect(re.names).to contain_exactly("café")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.names }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#named_captures" do
    it "returns a hash of names to indices" do
      expect(RE2::Regexp.new('(?P<bob>a)').named_captures).to eq("bob" => 1)
    end

    it "maps names to indices with several groups" do
      groups = RE2::Regexp.new('(?P<bob>a)(o)(?P<rob>e)').named_captures

      expect(groups).to eq("bob" => 1, "rob" => 3)
    end

    it "returns an empty hash for a pattern with no named groups" do
      expect(RE2::Regexp.new('(a)(b)').named_captures).to be_empty
    end

    it "returns an empty hash for an invalid regexp" do
      expect(RE2::Regexp.new('???', log_errors: false).named_captures).to be_empty
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.named_captures }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#scan" do
    it "returns a scanner" do
      r = RE2::Regexp.new('(\w+)')
      scanner = r.scan("It is a truth universally acknowledged")

      expect(scanner).to be_a(RE2::Scanner)
    end

    it "raises a type error if given invalid input" do
      r = RE2::Regexp.new('(\w+)')

      expect { r.scan(nil) }.to raise_error(TypeError)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.scan("test") }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#partial_match" do
    it "matches the pattern anywhere within the given text" do
      r = RE2::Regexp.new('f(o+)')

      expect(r.partial_match("foo bar")).to be_a(RE2::MatchData)
    end

    it "returns only the whole match if there are no capturing groups" do
      r = RE2::Regexp.new('fo+')

      expect(r.partial_match("foo bar").to_a).to eq(["foo"])
    end

    it "returns nil for nil" do
      re = RE2::Regexp.new('.*')

      expect(re.partial_match(nil)).to be_nil
    end

    it "matches against symbols" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.partial_match(:abc123)).to be_a(RE2::MatchData)
    end

    it "can set the number of submatches to extract", :aggregate_failures do
      r = RE2::Regexp.new('f(o+)(a+)')
      m = r.partial_match("fooaa bar", submatches: 1)

      expect(m[1]).to eq("oo")
      expect(m[2]).to be_nil

      m = r.partial_match("fooaa bar", submatches: 2)

      expect(m[1]).to eq("oo")
      expect(m[2]).to eq("aa")
    end

    it "raises an error if given non-hash options" do
      r = RE2::Regexp.new('f(o+)(a+)')

      expect { r.partial_match("fooaa bar", "not a hash") }.to raise_error(TypeError)
    end

    it "accepts options that can be coerced to a hash", :aggregate_failures do
      r = RE2::Regexp.new('f(o+)(a+)')

      m = r.partial_match("fooaa bar", nil)
      expect(m[1]).to eq('oo')

      m = r.partial_match("fooaa bar", [])
      expect(m[1]).to eq('oo')
    end

    it "accepts anything that can be coerced to a string" do
      r = RE2::Regexp.new('f(o+)(a+)')

      expect(r.partial_match(StringLike.new("fooaa bar"))).to be_a(RE2::MatchData)
    end

    it "does not allow the anchor to be overridden" do
      r = RE2::Regexp.new('(\d+)')

      expect(r.partial_match('ruby:1234', anchor: :anchor_both)).to be_a(RE2::MatchData)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.partial_match('test') }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end

  describe "#full_match" do
    it "only matches the pattern if all of the given text matches", :aggregate_failures do
      r = RE2::Regexp.new('f(o+)')

      expect(r.full_match("foo")).to be_a(RE2::MatchData)
      expect(r.full_match("foo bar")).to be_nil
    end

    it "returns only the whole match if there are no capturing groups" do
      r = RE2::Regexp.new('fo+')

      expect(r.full_match("foo").to_a).to eq(["foo"])
    end

    it "returns nil for nil" do
      re = RE2::Regexp.new('.*')

      expect(re.full_match(nil)).to be_nil
    end

    it "matches against symbols" do
      re = RE2::Regexp.new('(\w+)')

      expect(re.full_match(:abc123)).to be_a(RE2::MatchData)
    end

    it "can set the number of submatches to extract", :aggregate_failures do
      r = RE2::Regexp.new('f(o+)(a+)')
      m = r.full_match("fooaa", submatches: 1)

      expect(m[1]).to eq("oo")
      expect(m[2]).to be_nil

      m = r.full_match("fooaa", submatches: 2)

      expect(m[1]).to eq("oo")
      expect(m[2]).to eq("aa")
    end

    it "raises an error if given non-hash options" do
      r = RE2::Regexp.new('f(o+)(a+)')

      expect { r.full_match("fooaa", "not a hash") }.to raise_error(TypeError)
    end

    it "accepts options that can be coerced to a hash", :aggregate_failures do
      r = RE2::Regexp.new('f(o+)(a+)')

      m = r.full_match("fooaa", nil)
      expect(m[1]).to eq("oo")

      m = r.full_match("fooaa", [])
      expect(m[1]).to eq("oo")
    end

    it "accepts anything that can be coerced to a string" do
      r = RE2::Regexp.new('f(o+)(a+)')

      expect(r.full_match(StringLike.new("fooaa"), submatches: 0).to_a).to eq(["fooaa"])
    end

    it "does not allow the anchor to be overridden" do
      r = RE2::Regexp.new('(\d+)')

      expect(r.full_match('ruby:1234', anchor: :unanchored)).to be_nil
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.full_match('test') }.to raise_error(TypeError, /uninitialized RE2::Regexp/)
    end
  end
end
