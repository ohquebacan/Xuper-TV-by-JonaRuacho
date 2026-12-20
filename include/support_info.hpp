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
}
