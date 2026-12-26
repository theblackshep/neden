<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Neden</title>
  <desc>A closed parcel seen from the front: a lid over a box, a strip of tape, and a paper label asking why, each piece with a hard shadow, on a transparent background.</desc>
  <defs>
    <linearGradient id="main" x1="0" y1="0" x2="1" y2="1">
      <stop stop-color="{{ icon_main }}"/>
      <stop offset="1" stop-color="{{ icon_main_end }}"/>
    </linearGradient>
  </defs>
  <g transform="translate(256 256) scale(1.2) translate(-256 -260)">
    <!-- The box; one hard shadow, as the rest of the set. -->
    <rect x="96" y="160" width="320" height="256" rx="20" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <rect x="96" y="160" width="320" height="256" rx="20" fill="url(#main)"/>
    <!-- The lid, wider than the box. -->
    <rect x="80" y="98" width="352" height="84" rx="18" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <rect x="80" y="98" width="352" height="84" rx="18" fill="{{ icon_body }}" stroke="{{ icon_edge }}" stroke-width="3"/>
    <!-- The tape, over the lid and down the front. -->
    <path d="M222 98H290V206Q290 216 280 216H232Q222 216 222 206Z" fill="{{ icon_shadow }}" transform="translate(0 6)"/>
    <path d="M222 98H290V206Q290 216 280 216H232Q222 216 222 206Z" fill="{{ icon_mark }}"/>
    <!-- The label, and its question. -->
    <rect x="176" y="204" width="160" height="188" rx="16" fill="{{ icon_shadow }}" transform="translate(0 6)"/>
    <rect x="176" y="204" width="160" height="188" rx="16" fill="{{ icon_paper }}"/>
    <!-- Paper is pale in every theme, light ones included, and no theme color
         is dark in all of them, so the question is ink over the paper. -->
    <g opacity=".75">
      <path d="M222 268C222 224 290 224 290 268C290 294 256 294 256 324" fill="none" stroke="#000" stroke-width="24" stroke-linecap="round"/>
      <circle cx="256" cy="362" r="15" fill="#000"/>
    </g>
  </g>
</svg>
