import sys.thread.Tls;
class Main {
	static function main() {
		var t = new Tls<Int>();
		var r:Int = t.value = 5;
		trace(r, t.value);
		t.value = "text";
		trace(t.value);
	}
}
