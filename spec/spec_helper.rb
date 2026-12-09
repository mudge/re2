# frozen_string_literal: true

require "re2"

# To test passing objects that can be coerced to a String.
class StringLike
  attr_reader :str
  alias_method :to_str, :str

  def initialize(str)
    @str = str
  end
end

# To test passing frozen strings whose buffer Ruby can still replace: calling
# String#dedup on a frozen instance of a String subclass swaps its buffer for
# that of an existing interned string with the same contents and frees the
# original.
class StringSubclass < String
  def self.frozen_with_replaceable_buffer(contents)
    new.force_encoding(contents.encoding).concat(contents).freeze
  end
end

module ThreadHelpers
  # Runs the given block repeatedly in a new thread, raises an exception in
  # that thread as Timeout would and returns the thread.
  def interrupt_thread_running(&block)
    started = Queue.new
    thread = Thread.new do
      Thread.current.report_on_exception = false
      started << true
      loop(&block)
    end
    started.pop
    thread.raise(RuntimeError, "interrupted")
    thread
  end
end

RSpec.configure do |config|
  config.include ThreadHelpers

  config.expect_with :rspec do |expectations|
    expectations.include_chain_clauses_in_custom_matcher_descriptions = true
  end

  config.mock_with :rspec do |mocks|
    mocks.verify_partial_doubles = true
  end

  config.filter_run :focus
  config.run_all_when_everything_filtered = true
  config.disable_monkey_patching!
  config.warnings = true
  config.default_formatter = 'doc' if config.files_to_run.one?
  config.order = :random
  Kernel.srand config.seed
end
