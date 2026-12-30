import eval.luv.UVError;
import eval.luv.LuvException;

class Main {
    static function main() {
        var r:eval.luv.Result<Int> = Error(UV_EBUSY);
        Sys.println(r.isOk());
        try r.resolve() catch (e:LuvException) Sys.println(e.error.errName() + " " + e.message);
        Sys.println(UV_EINVAL.toString());
        Sys.println(UV_ENOSYS.toString());
    }
}
