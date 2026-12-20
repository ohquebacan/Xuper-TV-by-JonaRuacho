#pragma once
// Datos publicos del apartado "Apoyar" y de "Acerca de". Solo un enlace publico de
// donacion: nunca pongas aqui claves, tokens, CLABE, numeros de tarjeta ni de cuenta.
// Tras cambiar support_url, regenera el QR:  python3 tools/make_donation_qr.py
namespace xs {
inline constexpr const char* app_version="0.15.0";
// Quien mantiene esta version (aparece en Acerca de y en Apoyar).
inline constexpr const char* support_team="Oh! Qué Bacán";
// Servicio de la donacion, p. ej. "Mercado Pago", "PayPal", "Ko-fi".
inline constexpr const char* support_method="PayPal";
// Enlace publico de donacion. Vacio: el apartado Apoyar no se muestra en Inicio.
inline constexpr const char* support_url="https://www.paypal.com/ncp/payment/F8U8BWLLQ7MY6";
// Como se muestra en pantalla (sin https://www.).
inline constexpr const char* support_url_label="paypal.com/ncp/payment/F8U8BWLLQ7MY6";
inline constexpr const char* support_title="Invítanos un café";
inline constexpr const char* support_message=
    "Es voluntario y por la cantidad que prefieras.\n"
    "Nos ayuda a mantener y mejorar XuperTV NX; puedes usarla sin donar.";
inline bool support_enabled(){return support_url[0]!='\0';}
// Invitacion que salta sola: la primera vez que se abre la app y despues como mucho una vez
// cada 3 dias (la misma regla de tiempo que OQB Updater). "En otra ocasion" se habilita a los 4 s.
inline constexpr const char* support_popup_text=
    "XuperTV NX es gratis y lo seguirá siendo. Si te ha servido y quieres apoyar el proyecto, "
    "escanea el código con tu teléfono y colabora con la cantidad que prefieras.\n\n"
    "Es totalmente voluntario: puedes seguir usando la app con normalidad.";
inline constexpr long support_popup_every=3L*24*60*60;
inline constexpr int support_popup_wait=4;
}
