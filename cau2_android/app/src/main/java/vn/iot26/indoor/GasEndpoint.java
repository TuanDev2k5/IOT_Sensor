package vn.iot26.indoor;
import java.net.URI;

/** Constrains both the upload URL and ContentService redirects. */
public final class GasEndpoint {
    public static String normalize(String raw) {
        try {
            URI u=new URI(raw.trim());
            if (!"https".equalsIgnoreCase(u.getScheme()) || !"script.google.com".equalsIgnoreCase(u.getHost())
                    || u.getUserInfo()!=null || (u.getPort()!=-1 && u.getPort()!=443)
                    || !u.getPath().matches("/macros/s/[A-Za-z0-9_-]+/exec")) throw new Exception();
            return "https://script.google.com"+u.getPath();
        } catch (Exception e) { throw new IllegalArgumentException("Dán Web App URL https://script.google.com/macros/s/.../exec"); }
    }
    public static boolean allowedRedirect(URI from,URI target,int code) {
        if (!"https".equalsIgnoreCase(target.getScheme()) || target.getUserInfo()!=null
                || (target.getPort()!=-1 && target.getPort()!=443)) return false;
        String host=target.getHost();
        if (!"script.google.com".equalsIgnoreCase(host) && !"script.googleusercontent.com".equalsIgnoreCase(host)) return false;
        return (code==301 || code==302 || code==303)
                || ((code==307 || code==308) && from.getHost().equalsIgnoreCase(host));
    }
}
