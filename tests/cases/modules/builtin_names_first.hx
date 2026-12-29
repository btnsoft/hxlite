import a.*;
import b.Item;
import b.Float;
import a.*;

class Main {
	static function main() {
		Sys.println(b.inner.Inside.names());
		Sys.println(M.path((null : Item)));
		Sys.println(M.path((null : Int)));
		Sys.println(M.path((null : Float)));
		Sys.println(M.path((null : Array)));
		Sys.println(Item.where + " " + Std.string(Std.isOfType((1 : Dynamic), Int)));
	}
}
