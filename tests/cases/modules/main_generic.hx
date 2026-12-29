@:generic class G<T> {
	public static var n = 4;
	public static function show() return "show" + n;
}
@:generic class Main<T> {
	static var x = 3;
	static function main() {
		Sys.println(G.n++ + x);
		Sys.println(G.show());
	}
}
