class Fields {
	public function inferred()
		return 1;

	public function typed():Int
		return 1;

	public var value = 1;
	public var plain:Int;
}

@:build(Look.kinds()) class Building {}

class Main {
	static function main() {
		trace(Look.show());
	}
}
