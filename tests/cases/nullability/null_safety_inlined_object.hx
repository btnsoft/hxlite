class Item {
	public var size = 1;

	public function new() {}

	public inline function twice()
		return size + size;
}

@:nullSafety class Main {
	static function find():Null<Item>
		return new Item();

	static function main() {
		trace(find().twice());
	}
}
