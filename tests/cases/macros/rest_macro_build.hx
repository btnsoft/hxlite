@:build(Builder.keep())
class Main {
	static function first(...items) return (items[0] : Int);

	static function main() {
		function last(...items) return (items[items.length - 1] : String);
		trace(first(5, 6));
		trace(last("A", "B"));
	}
}
