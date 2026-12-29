import cpp.Callable;
import cpp.Object;
class Main {
    static function main() {
        var offset = 2;
        var obj:Object = { value: 4 };
        var data:cpp.Callable.CallableData<Int -> Int> = x -> x + offset;
        var cb = new Callable<Int -> Int>(data);
        Sys.println(cb(3));
        offset = 7;
        Sys.println(cb.call(obj.value));
    }
}
