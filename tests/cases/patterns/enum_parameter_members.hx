enum Tone { Low; High(n:Int); }
class Main {
	static function first<K:EnumValue>(k:K) return k.getIndex();
	static function second<K:Tone>(k:K) return k.getName() + k.getParameters();
	static function main() trace(first(High(1)), second(High(4)));
}
