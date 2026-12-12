import type { Metadata } from 'next';
import type { JSX, PropsWithChildren } from 'react';
import '../styles/entry.css';
import ThemeProvider from '../theme/ThemeProvider.tsx';
import App from './App.tsx';

const metadata: Metadata = {
  title: 'Vislly',
  icons: {
    icon: [
      {
        href: '/vislly/favicon-dark.svg',
        media: '(prefers-color-scheme: dark)',
        url: '/vislly/favicon-dark.svg',
      },
      {
        href: '/vislly/favicon-light.svg',
        media: '(prefers-color-scheme: light)',
        url: '/vislly/favicon-light.svg',
      },
    ],
  },
};

function RootLayout({ children }: Readonly<PropsWithChildren>): JSX.Element {
  return (
    <html lang="en">
      <body>
        <ThemeProvider>
          <App>{children}</App>
        </ThemeProvider>
      </body>
    </html>
  );
}

export { metadata };
export default RootLayout;
